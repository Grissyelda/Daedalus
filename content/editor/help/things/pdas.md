@order 14
@alias cards/pda pda pdas email message mail log video story objective objectives note read daedalus_pda idPDAItem
# PDAs, messages and objectives

A PDA is something somebody left behind: their messages, and their voice. The player picks it up, and `Tab` opens it. The player has one of their own too, for the messages and objectives you send them.

## Something to find

1. **Content > PDAs > New PDA**. Say whose it is, their **Job** and the **Place** they worked.
2. **New message**: who it's **From**, the **Subject**, and what it says.
3. **New audio log**: pick a **Sound** you brought in (drop a `.wav` or `.ogg` on the editor). Its **Words** show under it, for players who can't hear it.
4. **Put it in the level**. It goes where the middle of the view points, and its **PDA** card says whose it is.

A PDA is also in **Kits > Pickups**. Like any pickup it has a When/Do card: **When it's picked up**, unlock a door.

## Telling the player what to do

On any [When/Do card](things/rules):
- **Give an objective**: a few words ("Find the red key"), and more about it if you like. It stays on the player's PDA.
- **Objective done** crosses it off. Pick it from the ones this level gives.

Each Give an objective gives it once, so a zone the player walks through again doesn't bring back something they've done. Objectives are for their level, and the next one starts with none, as in DOOM 3. PDAs and messages go with the player.

## In the game

- `Tab` opens the PDA and puts it away; `Esc` puts it away too. The game goes on meanwhile, and being hurt puts it away, as in DOOM 3.
- PDAs already looked at are grey in the list.
- With no HUD to say so, new messages and objectives show as words at the bottom of the screen.
- Over DOOM 3, its own PDA opens, with its own PDAs, emails and logs.

## Deeper

> At **Understand**: **Send a message** on a When/Do card puts one of **Messages to send** on the player's own PDA. Messages have **To** and **Date**, a PDA can give a **Clearance**, and **Videos** lists the ones the project has. Things can also use the game's own PDAs and messages.

> **How it looks** is a GUI. In [the GUI panel](panels/gui), **New > PDA** starts from Daedalus's; **Use as the level's PDA** makes it this level's, and one called `pda` is every level's.

> At **Control**: it's all one file, `newpdas/daedalus_pdas.pda`, in the form DOOM 3 reads. The screen gets DOOM 3's names (`listPDAEmail`, `gui::PDAEmailText`) and answers its commands (`updatepda2`, `playpdaaudio`, `playpdavideo`, `close`).
