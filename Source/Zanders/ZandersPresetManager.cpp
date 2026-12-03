#include "ZandersPresetManager.h"

#include <algorithm>
#include <cmath>

namespace Zanders
{
    namespace
    {
        const juce::Identifier parameterTag  { "PARAM" };
        const juce::Identifier currentNameId { "presetName" };   // on the plug-in's state, saved with the project
        constexpr int formatVersion = 1;
        constexpr int maxNameLength = 128;          // what juce::File::createLegalFileName cuts a name to
        constexpr int mostNumberedCopies = 10000;   // an import gives up looking for a free name after this
    }

    struct PresetManager::ScopedChange
    {
        explicit ScopedChange (PresetManager& m) : manager (m)
        {
            manager.changingThread = juce::Thread::getCurrentThreadId();
            ++manager.activeChanges;
            ++manager.changeGeneration;
        }

        ~ScopedChange()
        {
            ++manager.changeGeneration;
            --manager.activeChanges;
        }

        ScopedChange (const ScopedChange&) = delete;
        ScopedChange& operator= (const ScopedChange&) = delete;

        PresetManager& manager;
    };

    PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s, Config c)
        : state (s), config (std::move (c)), presetFolder (defaultFolder (config.pluginName))
    {
    }

    juce::File PresetManager::defaultFolder (const juce::String& pluginName)
    {
       #if JUCE_MAC
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                   .getChildFile ("Library/Audio/Presets/Zanders").getChildFile (pluginName);
       #else
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Zanders").getChildFile (pluginName).getChildFile ("Presets");
       #endif
    }

    juce::Array<juce::File> PresetManager::getPresets() const
    {
        auto files = presetFolder.findChildFiles (juce::File::findFiles, false, "*" + config.fileExtension);
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0;
        });
        return files;
    }

    juce::String PresetManager::getCurrentName() const
    {
        const juce::ScopedLock lock (nameLock);
        return currentName;
    }

    void PresetManager::setCurrentName (const juce::String& name)
    {
        const juce::ScopedLock lock (nameLock);
        currentName = name;
    }

    juce::ValueTree PresetManager::copyState() const
    {
        // A load on this thread (a host saving from inside a parameter change)
        // can't finish while we wait, and one elsewhere normally takes well
        // under a millisecond: wait a little for it, then name no preset.
        const auto giveUpAt = juce::Time::getMillisecondCounter() + 250;
        for (;;)
        {
            const auto generation = changeGeneration.load();
            const bool changing = activeChanges.load() > 0;
            if (changing && changingThread.load() == juce::Thread::getCurrentThreadId())
                break;

            if (! changing)
            {
                auto copy = state.copyState();
                const auto name = getCurrentName();
                addExtra (copy);
                if (activeChanges.load() == 0 && changeGeneration.load() == generation)
                {
                    copy.setProperty (currentNameId, name, nullptr);
                    return copy;
                }
            }

            if (juce::Time::getMillisecondCounter() > giveUpAt)
                break;
            juce::Thread::yield();
        }

        auto copy = state.copyState();
        addExtra (copy);
        copy.setProperty (currentNameId, juce::String(), nullptr);
        return copy;
    }

    void PresetManager::replaceState (const juce::ValueTree& savedState)
    {
        const ScopedChange change (*this);
        setCurrentName (savedState.getProperty (currentNameId).toString());
        auto parameters = savedState.createCopy();
        parameters.removeProperty (currentNameId, nullptr);   // the name lives here, not on the live tree
        juce::ValueTree extra;
        if (config.extra.isUsed())
        {
            extra = parameters.getChildWithName (config.extra.tag);
            parameters.removeChild (extra, nullptr);           // and the extra settings with the plug-in
        }
        state.replaceState (parameters);
        if (config.extra.isUsed())
            config.extra.apply (extra);
    }

    void PresetManager::addExtra (juce::ValueTree& tree) const
    {
        if (! config.extra.isUsed())
            return;
        if (auto extra = config.extra.capture(); extra.hasType (config.extra.tag))
            tree.appendChild (extra, nullptr);
    }

    juce::String PresetManager::normalisedName (const juce::String& typed)
    {
        // The whole leading run of dots and spaces: trimming them one kind at a
        // time would leave ". .Hidden" as ".Hidden", a hidden file.
        const auto legal = juce::File::createLegalFileName (typed.trim());
        int start = 0;
        while (start < legal.length() && (legal[start] == '.' || juce::CharacterFunctions::isWhitespace (legal[start])))
            ++start;
        return legal.substring (start).trimEnd();
    }

    juce::String PresetManager::saveableName (const juce::String& typed)
    {
        const auto name = normalisedName (typed);
        return isReservedName (name) ? juce::String() : name;
    }

    bool PresetManager::isReservedName (const juce::String& name)
    {
        return name.trim().equalsIgnoreCase ("Init");
    }

    bool PresetManager::isSoundParameter (const juce::String& id) const
    {
        return ! config.leftOut.contains (id);
    }

    bool PresetManager::isFactory (const juce::String& name) const
    {
        return std::any_of (config.factory.begin(), config.factory.end(),
                            [&name] (const Factory& f) { return f.name == name; });
    }

    juce::ValueTree PresetManager::capture() const
    {
        juce::ValueTree preset (config.presetTag);
        preset.setProperty ("version", formatVersion, nullptr);

        for (const auto* p : state.processor.getParameters())
            if (const auto* withId = dynamic_cast<const juce::RangedAudioParameter*> (p);
                withId != nullptr && isSoundParameter (withId->getParameterID()))
            {
                juce::ValueTree value (parameterTag);
                value.setProperty ("id", withId->getParameterID(), nullptr);
                value.setProperty ("value", withId->convertFrom0to1 (withId->getValue()), nullptr);
                preset.appendChild (value, nullptr);
            }
        addExtra (preset);
        return preset;
    }

    bool PresetManager::apply (const juce::ValueTree& preset)
    {
        if (! preset.hasType (config.presetTag))
            return false;

        for (auto* p : state.processor.getParameters())
        {
            auto* withId = dynamic_cast<juce::RangedAudioParameter*> (p);
            if (withId == nullptr || ! isSoundParameter (withId->getParameterID()))
                continue;

            // A value that isn't a finite number (a damaged or hand-edited file
            // saying "nan") counts as missing: JUCE's range clamps let NaN through.
            const auto saved = preset.getChildWithProperty ("id", withId->getParameterID());
            const auto value = saved.isValid() ? (float) saved.getProperty ("value") : 0.0f;
            const float normalised = saved.isValid() && std::isfinite (value) ? withId->convertTo0to1 (value)
                                                                               : withId->getDefaultValue();
            withId->beginChangeGesture();
            withId->setValueNotifyingHost (normalised);
            withId->endChangeGesture();
        }
        if (config.extra.isUsed())
            config.extra.apply (preset.getChildWithName (config.extra.tag));
        return true;
    }

    juce::File PresetManager::fileFor (const juce::String& name) const
    {
        return presetFolder.getChildFile (juce::File::createLegalFileName (name.trim()) + config.fileExtension);
    }

    juce::String PresetManager::save (const juce::String& name)
    {
        const auto saveable = saveableName (name);
        if (saveable.isEmpty())
            return isReservedName (normalisedName (name))
                       ? "Init is the default sound. Give the preset another name."
                       : "Give the preset a name.";
        return writeAs (saveable);
    }

    juce::String PresetManager::writeAs (const juce::String& name)
    {
        if (const auto made = presetFolder.createDirectory(); made.failed())
            return "Couldn't make the presets folder: " + made.getErrorMessage();

        if (const auto error = write (capture(), fileFor (name)); error.isNotEmpty())
            return error;
        setCurrentName (name);
        return {};
    }

    bool PresetManager::currentIsSaved() const
    {
        const auto name = getCurrentName();
        return name.isNotEmpty() && fileFor (name).existsAsFile();
    }

    juce::String PresetManager::update()
    {
        if (! currentIsSaved())
            return "There's no saved preset to update.";
        return writeAs (getCurrentName());   // its own file, whatever it's called
    }

    juce::String PresetManager::remove (const juce::String& name)
    {
        const auto file = fileFor (name);
        if (name.trim().isEmpty() || ! file.existsAsFile())
            return "There's no preset called " + name.trim() + ".";
        if (! file.deleteFile())
            return "Couldn't delete " + file.getFullPathName() + ".";
        if (getCurrentName() == file.getFileNameWithoutExtension())
            setCurrentName ({});
        return {};
    }

    juce::String PresetManager::exportTo (const juce::File& file) const
    {
        return write (capture(), file.withFileExtension (config.fileExtension));
    }

    juce::String PresetManager::notAPreset (const juce::File& file) const
    {
        return file.getFileName() + " isn't a " + config.pluginName + " preset.";
    }

    juce::String PresetManager::load (const juce::File& file)
    {
        const auto preset = read (file);
        if (! preset.hasType (config.presetTag))
            return notAPreset (file);
        const ScopedChange change (*this);
        apply (preset);
        setCurrentName (file.getFileNameWithoutExtension());
        return {};
    }

    void PresetManager::loadInit()
    {
        const ScopedChange change (*this);
        apply (juce::ValueTree (config.presetTag));   // mentions nothing, so all of it returns to its default
        setCurrentName ({});
    }

    juce::String PresetManager::importFrom (const juce::File& file)
    {
        const auto preset = read (file);
        if (! preset.hasType (config.presetTag))
            return notAPreset (file);

        // Keep a copy beside the others, under its own name made legal like a
        // saved preset's (numbered if another preset has it, or it's Init's);
        // the same file imported again isn't copied twice. A file already in
        // the folder under a name that keeps that rule is used as it is; any
        // other (say an old Init.tapestop there) gets a numbered copy and
        // stays as it was.
        auto name = normalisedName (file.getFileNameWithoutExtension());
        if (name.isEmpty())
            name = config.pluginName + " preset";

        auto kept = file;
        const bool keptAsItIs = file.getParentDirectory() == presetFolder && file.hasFileExtension (config.fileExtension)
                                  && name == file.getFileNameWithoutExtension() && ! isReservedName (name);
        if (! keptAsItIs)
        {
            if (const auto made = presetFolder.createDirectory(); made.failed())
                return "Couldn't make the presets folder: " + made.getErrorMessage();
            int number = isReservedName (name) ? 2 : 1;
            kept = numberedFileFor (name, number);
            while (kept.existsAsFile() && ! kept.hasIdenticalContentTo (file))
            {
                if (++number > mostNumberedCopies)
                    return "Couldn't find a free name for " + file.getFileName() + " in the presets folder.";
                kept = numberedFileFor (name, number);
            }
            if (! kept.existsAsFile() && ! file.copyFileTo (kept))
                return "Couldn't copy " + file.getFileName() + " into the presets folder.";
        }

        const ScopedChange change (*this);
        apply (preset);
        setCurrentName (kept.getFileNameWithoutExtension());
        return {};
    }

    juce::File PresetManager::numberedFileFor (const juce::String& name, int number) const
    {
        if (number <= 1)
            return fileFor (name);
        const auto suffix = " (" + juce::String (number) + ")";
        return fileFor (name.substring (0, maxNameLength - suffix.length()).trimEnd() + suffix);
    }

    juce::ValueTree PresetManager::makePreset (const Factory& factory) const
    {
        juce::ValueTree preset (config.presetTag);
        preset.setProperty ("version", formatVersion, nullptr);
        for (const auto& [id, value] : factory.values)
        {
            juce::ValueTree parameter (parameterTag);
            parameter.setProperty ("id", id, nullptr);
            parameter.setProperty ("value", value, nullptr);
            preset.appendChild (parameter, nullptr);
        }
        if (config.extra.isUsed() && factory.extra.hasType (config.extra.tag))
            preset.appendChild (factory.extra.createCopy(), nullptr);
        return preset;
    }

    int PresetManager::installFactoryPresets() const
    {
        // A marker in the folder records that they've all been written. Until
        // then a list beside it names the ones already in, so one that couldn't
        // be written (a full disk, say) is tried again next time, while one
        // that was in and has been deleted since stays deleted.
        const auto marker = presetFolder.getChildFile (".factory-presets-1");
        if (marker.existsAsFile() || presetFolder.createDirectory().failed())
            return 0;

        const auto progress = presetFolder.getChildFile (".factory-presets-1-installed");
        juce::StringArray installed;
        if (progress.existsAsFile())
            installed.addLines (progress.loadFileAsString());

        int written = 0;
        bool allIn = true;
        for (const auto& factory : config.factory)
        {
            if (installed.contains (factory.name))
                continue;
            const auto file = fileFor (factory.name);
            bool in = file.existsAsFile();
            if (! in && write (makePreset (factory), file).isEmpty())
            {
                in = true;
                ++written;
            }
            if (in)
                installed.add (factory.name);
            else
                allIn = false;
        }

        if (allIn)
        {
            marker.create();
            progress.deleteFile();
        }
        else
        {
            progress.replaceWithText (installed.joinIntoString ("\n"));
        }
        return written;
    }

    juce::String PresetManager::write (const juce::ValueTree& preset, const juce::File& file)
    {
        if (const auto xml = preset.createXml(); xml == nullptr || ! xml->writeTo (file))
            return "Couldn't write " + file.getFullPathName() + ".";
        return {};
    }

    juce::ValueTree PresetManager::read (const juce::File& file)
    {
        if (const auto xml = juce::XmlDocument::parse (file))
            return juce::ValueTree::fromXml (*xml);
        return {};
    }
}
