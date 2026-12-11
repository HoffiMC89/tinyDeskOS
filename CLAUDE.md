# tinyDeskOS: guidance for Claude

tinyDeskOS is open firmware for the Guition JC8012P4A1C desk display. The person you are working
with may be its author, a contributor, or someone setting up their own display. These rules hold
for all of them. A file named CLAUDE.local.md, if present, adds that person's own rules.

## Setting up a display
- Follow SETUP.md, including its section "For Claude Code". `./deskos doctor` shows what is done
  and what comes next.
- Commands that ask for a password, key or private link are run by the person in their own
  terminal, never by you. Never ask for a secret in the chat and never write one into a file.

## Public code and the owner folder
- The code is the same for everyone. Whatever belongs to one display (places, pipelines, theme,
  logo, fonts, holdings, signing key) lives in `owner/`, which is never committed.
- New features go into the public code with neutral defaults. A value that is one person's own
  goes through `owner/config.txt` or `owner/appearance.txt`, with a line in the example file.
- Sample data uses made-up names. Never copy real names, meetings, deals, tasks or addresses from
  someone's accounts into code, comments, documents or pictures.

## Secrets and private data
- Never commit Wi-Fi credentials, API keys, tokens, private calendar links or signing keys.
- Keep real values in ignored files. Commit only *.example templates with placeholders.
- The commit check must be on: `git config core.hooksPath tools/git-hooks`. Do not bypass it
  (no `--no-verify`). If it stops a commit, fix the cause.
- If a secret is ever committed, stop and tell the person. Do not just delete it in a new commit:
  the history has to be cleaned and the secret replaced.
- Never read, print, copy or commit anything in `owner/keys/`.

## Changing screens and the firmware
- Draw a changed screen with the preview tool and show it before it goes onto a display.
- Installing on a display (`./deskos deploy`, `install`, `usb-update`, `restore`) needs the
  person's clear yes for that build.
- Raise `firmware/version.txt` and the note in `firmware/main/whats_new.h` with each release.
- The display reads from the services it is connected to. Do not add anything that writes to a
  person's accounts, sends data to a new host, or uses the camera or microphone in a new way
  without asking first.

## Licence and credits
- The project is under the GNU General Public License, version 3 or later. Keep LICENSE,
  THIRD-PARTY-NOTICES.md and the About page's notices with every copy.
- Anything taken from elsewhere gets a line in THIRD-PARTY-NOTICES.md with its origin and licence.
