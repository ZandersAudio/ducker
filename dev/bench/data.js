window.BENCHMARK_DATA = {
  "lastUpdate": 1796337828411,
  "repoUrl": "https://github.com/ZandersAudio/ducker",
  "entries": {
    "Ducker DSP": [
      {
        "commit": {
          "author": {
            "email": "152227414+Zanders214@users.noreply.github.com",
            "name": "Dennis Zanders",
            "username": "Zanders214"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "3d345f2cd18e5f9fd766cc0aa5eac10fb491010c",
          "message": "Merge pull request #1 from ZandersAudio/claude/ducker\n\nAdd Ducker, a ducker that plays a curve you draw",
          "timestamp": "2026-12-03T23:40:46+01:00",
          "tree_id": "5e88741b44c399d3d04c096d880a78df1234a752",
          "url": "https://github.com/ZandersAudio/ducker/commit/3d345f2cd18e5f9fd766cc0aa5eac10fb491010c"
        },
        "date": 1796337828131,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "processBlock",
            "value": 5899.978,
            "unit": "ns/block"
          },
          {
            "name": "DSP load @48k/512",
            "value": 0.055,
            "unit": "%"
          },
          {
            "name": "processBlock (running)",
            "value": 3510.619,
            "unit": "ns/block"
          },
          {
            "name": "processBlock (sync)",
            "value": 7756.511,
            "unit": "ns/block"
          }
        ]
      }
    ]
  }
}