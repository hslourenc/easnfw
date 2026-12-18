# Agent Instructions

## Repository state

- This repository is mid-refactor. Expect some inconsistencies; follow the
  relevant current files and the scope of the task rather than inferring a
  design from unrelated or legacy code.
- Users may have uncommitted edits. Inspect the worktree and relevant files
  before editing, preserve unrelated changes, and keep changes focused.
- Check for the local, untracked `agents/boards_info.txt` file for connected
  board serial numbers. Do not commit board-specific information.
- Check whether nRF Connect MCP tools are available for discovering boards,
  SDKs, building, flashing, and serial output. They may not be enabled.
- The Nordic MCP server can search Nordic and Zephyr documentation and
  tutorials, look up Kconfig symbols by SDK version and board, and provide
  workflow guidance for nRF Connect SDK development. Treat search results as
  reference material and verify them against the SDK version in use.

## Code

- Prefer readable code over optimizations that have not been shown necessary.
- Document function headers and important defines, structs, enums, and unions
  with clear, concise Doxygen-style comments.
- Explain the reasoning behind non-obvious code choices in short, clear
  comments.

## Documentation

- Report every new item added to the open items chapter to the user.
- Remove an open item completely from the chapter once it has been handled.
- Record observed firmware limitations in the Limitations chapter; track
  unresolved work separately in Open Items.
- Use the full names EASNFW-SENSOR, EASNFW-CLOUD, EASNFW-CLI, and
  EASNFW-SENSOR-SHELL rather than SENSOR, CLOUD, CLI, or SHELL when referring
  to those components.
- Prefer Sphinx references to repeating symbol names or duplicating
  documentation when a documentation target exists. Use inline code for
  source symbols without documentation targets.
- In test cases, put actions and setup only under **Procedure** and observable
  outcomes only under **Expected results**. Match the terminology, command
  formatting, and case style of nearby test cases.
- For regression selection, trace each changed source file or implementation
  section to its owning requirements, then select the linked verification cases.
  This source-to-requirement trace keeps regression coverage focused and makes
  omitted or blocked cases explicit.
- Keep each requirement's project-owned and external implementation references
  current when changing the requirement or its implementation.
- Python dependencies for documentation and EASNFW-CLI are listed in
  `env-cfg/docs-requirements.txt` and `env-cfg/easnfwcli-requirements.txt`,
  respectively; see the development and verification chapters for setup.

### Writing requirements

- Requirement statements should usually follow the format "When/after
  `<event>`, if `<condition>`, `<actor>` shall `<action/sequence>`". Treat it as
  guidance and do not force it when it does not read naturally; conditions may
  also be stated within the sequence steps.
- Keep requirement statements straightforward, with consistent language and
  format across requirements.
- Keep prose, context, and definitions of variables, objects, and structures in
  the requirement's **Context** section, not in the **Requirement Statement**.
- Do not put consequences of a requirement in the Context (for example,
  "therefore the callback must not block"); they follow from the statement.
- Use "shall" only in requirement statements, never elsewhere in the
  requirements chapters.
- Each requirement is owned by a specific module, thread or other named
  actor (for example, "the IFL UART module"), not by an anonymous callback or
  function; list events and similar triggers in the objects chapter.

## Design considerations

- Consider simpler solutions before adding complexity. Prefer a more complex
  solution when simplification would create more problems or open items; use
  judgment for each case.
- The inter-firmware communication runs at a high baud rate (1 Mbaud) and
  receives large chunks of data. Consider this in design decisions affecting
  the communication between the firmwares, for example by keeping the UART
  event handlers (interrupt context) short and doing the data processing in
  threads.

## Building the firmware

- On Linux/macOS, prefer `tools/build/build.py`:
  `python3 tools/build/build.py --ncs-path ~/ncs/v3.4.2`. It requires Python 3.9+ and
  `nrfutil sdk-manager` with a matching installed toolchain; it needs no
  additional host Python packages. The selected toolchain supplies `west`
  and build-time Python.
- `--component` selects `easnfw-sensor`, `easnfw-cloud`, or `both` (default).
  `--build-type` selects `development` (default), `production`, `debug`,
  `verification`, or `natural`.
- Builds are always pristine. Defaults are
  `fw/easnfw-sensor/build_<build_type>` and
  `fw/easnfw-cloud/build_<build_type>`. Use `--out-dir-sensor` and
  `--out-dir-cloud` for separate retained outputs. Never point outputs at
  source trees or unrelated data. SDK build output paths cannot contain
  whitespace; the script rejects them before invoking the build.
- `--signing-key PATH` overrides application and MCUboot signing settings
  together. Do not commit keys; default SDK signing keys are not release keys.
- `--static-analysis` enables optional GCC analysis for project-owned
  application/shared C sources, including the application-side trial watchdog.
  It is off by default. Keep analyzer flags off SDK/generated sources even
  when the SDK adds sources to the `app` target. Included SDK headers still
  need parsing. Verify actual compiler flags; MCUboot/TF-M remain excluded.
  Analysis builds disable switch-table conversion for a reproduced GCC 14 analyzer
  false positive; do not apply that workaround to ordinary builds.
- The script builds only; before any separate flashing operation, verify
  the build directory, board and unique probe identity. See the development
  chapter for environment setup, direct `west` commands and analysis limits.
- Run helper tests with
  `python3 -m unittest discover -s tools/build/tests -p test_build.py`.
  The CMake source-scope regression needs CMake and GCC 10+; use the SDK
  environment when these tools are not on the host PATH.

## Building the documentation

- The documentation virtual environment (`.venv`) is local and is not
  committed. If it is missing, create it and install the requirements:

  ```sh
  python3 -m venv .venv
  source .venv/bin/activate
  python -m pip install -r env-cfg/docs-requirements.txt
  ```

- For each new shell, activate the environment before building:

  ```sh
  source .venv/bin/activate
  export PLANTUML_JAR=/path/to/plantuml.jar
  sphinx-build -b html docs/sphinx/source docs/sphinx/build/html
  ```

  Documentation builds also require Java. See
  `env-cfg/docs-requirements.txt` and
  `docs/sphinx/source/chapters/developing_easnfw.rst` for setup details.
