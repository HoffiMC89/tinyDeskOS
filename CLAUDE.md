# Tiny Desk OS: rules for Claude

Private rules (local only, may not exist on other machines): @~/.claude/tinydeskos-private.md

## Identity and privacy
- Every commit must be authored and committed as: Lars H. <181295428+HoffiMC89@users.noreply.github.com>. Check git config user.name and user.email before committing. Stop if they differ. (Git drops the trailing full stop, so the log shows "Lars H".)
- Never add real names, email addresses, employer names, locations or other identifying details to code, comments, docs, commit messages, tags or package metadata. Author fields (LICENSE, idf_component.yml, library.json, README) use "Lars H." only.
- Before every push, list the identities of the commits being pushed (git log --format='%an <%ae> | %cn <%ce>' @{u}..HEAD | sort -u, or the full history if there is no upstream). Stop if anything other than the noreply identity appears.

## Secrets
- Never commit Wi-Fi credentials, API keys, tokens or account credentials for calendar, weather or market data services.
- Keep real values in gitignored files. Commit only *.example templates with placeholders.
- If a secret is ever committed, stop and tell me. Do not just delete it in a new commit; history must be cleaned and the key rotated.

## GitHub
- Repo: HoffiMC89/tinyDeskOS. Never change its visibility. I decide when it goes public and do it myself.
- Never force push and never delete the default branch.
- Do not create personal access tokens, SSH keys, deploy keys, webhooks, GitHub Apps or Actions secrets. If something seems to need one, stop and ask.
- Never type passwords, 2FA codes or keys. If anything asks for them, stop.
- Do not invite collaborators, install apps, or change billing, profile or account settings.
- Do not touch any other repository.
- Ask me before any action that creates, changes or deletes something on GitHub.
