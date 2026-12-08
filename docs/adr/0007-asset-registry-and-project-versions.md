# 0007 Assets keep an identity in their own file; the registry is worked out, never stored as truth; projects carry a format version and upgrade with a backup

Status: Accepted
Date: 2026-12-08

## Context

A project's assets are the models it brought in, the sounds, the materials made in the editor, its pieces and its levels. Each already has one canonical file (decision records 0002 and 0004, and the sound shader's settings line): `models/imported/<name>/<name>.import`, `sound/imported_<name>.sndshd`, `materials/<name>.mtr`, `maps/prefabs/<name>.map`, `maps/<level>.map`. DOOM 3 refers to everything by name: a thing's `model`, a speaker's `s_shader`, a face's material. Nothing says what uses what, a renamed folder silently breaks every level using it, an unused asset is invisible, and a project opened by a newer Daedalus is read as if nothing changed.

The user's engine reviews ask for stable identities, a list of what uses each asset, dependable reimport, checks for missing, unused, duplicate and out-of-date assets, and projects that upgrade safely, with a plain message and a backup, never silently (roadmap A17 and A21).

## Decision

**Identity.** Every asset gets an id, 16 hex digits, written into its own canonical file: an `id` line in the `.import`, an `id` key on the `daedalus-sound` and `daedalus-material` settings lines, and `daedalus_id` on the worldspawn of pieces and levels. The editor gives one to anything it makes, and keeps it across rewrites. The game never reads it. People never see it below Control.

**The registry is worked out.** At start-up and whenever the editor writes a file, it scans the project's own files (never the game's): each asset's kind, name, id, canonical file and what it is made from (a model's source file, a material's pictures), and what each level and piece uses (models, sounds, materials, ragdolls, pieces). It keeps that in memory. The last-known name of each id is cached in `generated/assets.cache`, which is made by Daedalus for itself: deleting it loses only rename detection for files already renamed.

**What the registry gives.**
- Used by and Uses, for any asset (Content panel at Understand; `editorUses` in the console).
- Problems, across the project: an asset nothing uses (note); two assets with one id, from copying a folder (warning, with a fix that gives the copy its own id); two models brought in from the same source file (note); a model whose source changed since it was brought in (note, with Bring in again); and a name a level uses that went missing because its asset was renamed (the missing-thing warning gains a fix: point to the new name, in every level and piece).

**Project versions.** `project.daedalus` carries `format N`. No line means format 0. The editor knows the steps from each format to the next. When a project with an older format opens, the editor says so and lists what will change; nothing is written until the person presses Upgrade. Upgrading first copies every file it will change to `backups/<date-time>/`, keeping their paths, then runs the steps and writes the new format. A project from a newer Daedalus opens with a plain warning that saving may lose what the newer version added. Engine content (no `project.daedalus`) is never upgraded.

Format 1 (this record): every asset has an id, and rule keys use the quote-free form (`when triggered do message - : Find the exit`), since map files can't hold double quotes in a value.

The settings lines themselves don't get their own version: each is keyword based and reads older lines with defaults for missing keys. When a change can't be read that way, it becomes a format step.

## Consequences

- Renaming outside the editor is recoverable: the id finds the asset under its new name, and one fix updates every reference.
- Problems can tell people what's unused before packaging (Phase 6) without a separate database to keep in step; the cost is a scan of the project's own files, small next to the game's data.
- Copying a project folder copies ids; that is fine between projects, and within one project the duplicate check catches it.
- Every future change to what the editor writes must either stay readable by the keyword readers or add a format step with its upgrade.
- Backups accumulate in `backups/`; Share leaves them out.
