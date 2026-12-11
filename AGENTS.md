# Agent Instructions

## Repository state

- This repository is mid-refactor. Expect some inconsistencies; follow the
  relevant current files and the scope of the task rather than inferring a
  design from unrelated or legacy code.
- Users may have uncommitted edits. Inspect the worktree and relevant files
  before editing, preserve unrelated changes, and keep changes focused.
- Check for a local, untracked `boards_info` file at the repository root for
  connected board serial numbers. Do not commit board-specific information.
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
- Use the full names EASNFW-SENSOR, EASNFW-CLOUD, EASNFW-CLI, and
  EASNFW-SENSOR-SHELL rather than SENSOR, CLOUD, CLI, or SHELL when referring
  to those components.
- Prefer Sphinx references to repeating symbol names or duplicating
  documentation. Use the appropriate qualified C-domain roles, such as
  `:c:struct:`, `:c:member:`, and `:c:enumerator:`.
- Keep generated API documentation sourced from public headers. Avoid a
  separate generated-doc section for a symbol when its containing enum or
  struct directive already documents it.
- In test cases, put actions and setup only under **Procedure** and observable
  outcomes only under **Expected results**. Match the terminology, command
  formatting, and case style of nearby test cases.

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
  bash build_docs.sh
  ```
