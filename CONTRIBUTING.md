# Contributing to RevoCoin

RevoCoin is an independent, fair-launch proof-of-work currency. Contributions are
welcome, but the project has a strict rule: **do not promise a price, liquidity,
or returns, and do not fabricate volume, demand, holders, or market data.**

## Before changing consensus

Consensus changes can invalidate existing chains and break C++/JavaScript
compatibility. A consensus change should include:

- a written rationale in the pull request;
- updates to `docs/WHITEPAPER.md` if the rules change;
- C++ unit tests and JavaScript tests;
- a shared fixed vector when serialization, hashing, addresses, or signatures
  change;
- a compatibility test update in `test/compat.test.js`;
- a changelog entry.

If a change alters the genesis block or address format, it is a new chain, not a
backward-compatible upgrade.

## Build and test

Windows prerequisites: CMake 3.24+, Visual Studio C++ build tools, Git, and
Node.js 22+.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
.\build\Release\revocoin.exe selftest
.\build\Release\revocoin_tests.exe
npm.cmd test
```

The Qt wallet is optional:

```powershell
cmake -S . -B build-qt -G "Visual Studio 18 2026" -A x64 -DREVOCoin_BUILD_GUI=ON
cmake --build build-qt --config Release
```

## Code style

- C++20, four-space indentation, `snake_case` for functions and variables,
  `PascalCase` for types.
- JavaScript uses two-space indentation, single quotes, semicolons, and ESM.
- Keep serialization and hashing explicitly little-endian and fixed-width.
- Do not add a dependency when the standard library or an existing dependency
  is sufficient.
- Prefer small, readable functions over clever abstractions.

## Pull requests

- Keep one logical change per pull request.
- Include tests for new behavior and regressions.
- Update the README, whitepaper, or roadmap when user-facing behavior changes.
- Do not commit build artifacts, wallet files, chain data, or private keys.
- Never include a real private key in a test fixture. Use the public test
  vectors committed in the test suite.

## Security

This project has not been audited and is not suitable for custodying assets.
If you find a consensus bug, open a private report with the maintainers rather
than publishing an exploit against a running node.
