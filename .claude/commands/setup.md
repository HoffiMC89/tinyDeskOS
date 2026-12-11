---
description: Set up a tinyDeskOS display step by step, from the factory state to your own accounts
---

Help the person set up their display by following SETUP.md in this folder.

1. Read SETUP.md completely first, including the section "For Claude Code". Its rules are binding.
2. Run `./deskos doctor` and tell the person in two or three sentences where they stand.
3. Go through the steps in order. Before each one, say in one sentence what it does and how long it
   takes. After each one, run `./deskos doctor` again and confirm the result.
4. Commands that ask for a password, key or private link are run by the person in their own
   terminal, never by you. Never ask for a secret in the chat.
5. Finish with `./deskos status` and a short summary: what works, what is not connected yet, and
   which two folders to back up (`backup/` and `owner/keys/`).

$ARGUMENTS
