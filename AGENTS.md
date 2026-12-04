# Agent Instructions

## Repository state

- This repository is mid-refactor. Expect some inconsistencies; follow the
  relevant current files and the scope of the task rather than inferring a
  design from unrelated or legacy code.
- Users may have uncommitted edits. Inspect the worktree and relevant files
  before editing, preserve unrelated changes, and keep changes focused.

## Documentation

- Prefer Sphinx references to repeating symbol names or duplicating
  documentation. Use the appropriate qualified C-domain roles, such as
  `:c:struct:`, `:c:member:`, and `:c:enumerator:`.
- Keep generated API documentation sourced from public headers. Avoid a
  separate generated-doc section for a symbol when its containing enum or
  struct directive already documents it.
- In test cases, put actions and setup only under **Procedure** and observable
  outcomes only under **Expected results**. Match the terminology, command
  formatting, and case style of nearby test cases.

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
