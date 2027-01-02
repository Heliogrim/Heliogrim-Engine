---
name: heliogrim-editor
description: Use for questions about the open Heliogrim project (scene, actors, assets, references, problems, settings, log). Asks the running editor instead of reading project files.
---

# Reading the open Heliogrim project

- Use the commands below instead of reading or editing project files.
- Start with `status`.
- Find ids with `find` or `tree`, then `describe`.
- The interface is read-only.
- Secret values print as `<secret>`. Do not search for them elsewhere.

# Heliogrim editor commands

Call `Heliogrim-Tool.Agent <command> [arguments]` from inside the project folder. The first call asks the author for approval in the editor and can wait up to 120 s. Exit codes: 0 ok, 1 failed, 2 usage.

**connect**: Asks the user to let this client read the project.
`connect [--name <text>]`
- `--name <text>`: Name the user is asked about.

**describe**: Shows the fields of one actor, component or asset.
`describe <id>`
- `<id>`: Id of the actor, component or asset.

**find**: Finds assets (--type, --name, --path) or actors of loaded levels (--label, --component).
`find [--type <text>] [--name <text>] [--path <text>] [--label <text>] [--component <text>]`
- `--type <text>`: Asset type name.
- `--name <text>`: Part of the asset name.
- `--path <text>`: Start of the asset path.
- `--label <text>`: Part of the actor label.
- `--component <text>`: Component type of the actor.

**fix-list**: Lists the fixes of the diagnostics of one object. No fix is applied.
`fix-list <id>`
- `<id>`: Id of the actor, component, asset or level.

**help**: Lists the commands, or describes one.
`help [<command>]`
- `<command>`: Command to describe.

**log**: Shows the newest lines of the current log file.
`log [--level <debug|info|warning|error>] [--contains <text>]`
- `--level <debug|info|warning|error>`: Only lines of this level.
- `--contains <text>`: Only lines with this text.

**problems**: Checks all loaded levels and assets.
`problems`

**refs-from**: Shows what an asset or component refers to.
`refs-from <id>`
- `<id>`: Id of the asset or component.

**refs-to**: Shows what refers to an asset. Only loaded content is covered.
`refs-to <id>`
- `<id>`: Id of the asset.

**selection**: Shows the selected actor or component.
`selection`

**settings-list**: Lists the settings with type and value; secret values are not shown.
`settings-list [--name <text>]`
- `--name <text>`: Only settings whose name holds this text.

**status**: Shows the editor this client talks to.
`status`

**tree**: Shows the loaded levels, their actors and component hierarchies.
`tree [--root <text>] [--depth <number>]`
- `--root <text>`: Id of the level, actor or component to start at.
- `--depth <number>`: Rows this many steps below the root at most. Default: 4294967295.

**validate**: Checks one object or level, or all loaded levels when no id is given.
`validate [<id>]`
- `<id>`: Id of the actor, component, asset or level.

## Shared rules

- `--limit <number>` is taken by find, fix-list, log, problems, refs-from, refs-to, settings-list, tree, validate. Range: 1 to 500. Default: 50.
- `--after <text>` is taken by find, fix-list, problems, refs-from, refs-to, settings-list, tree, validate. Cursor of the previous page.
- `--format <text|json>` is taken by describe, find, fix-list, help, log, problems, refs-from, refs-to, selection, settings-list, status, tree, validate. Output format. Default: text.
- Ids are guids as printed by `find`.
