# Adding a character to UNI2

A character is a mod pack: a folder in `<game>\UNI2-IM\Packs\` that holds the character's files and a
`mod.ini` declaring it. You never edit the game's character tables by hand. The mod writes them when
the game starts.

## 1. Pick a number

With the mod, the game has room for **60 characters: `chr000` to `chr059`**. It uses `000` to `027`
itself, so a new character takes a number from **`028` to `059`**. The game alone stops at `chr038`;
the mod widens its character tables when it starts. If the log shows `CharaCeiling: off` or a reason
it could not widen them, the limit is back to `038`.

Characters past `038` do not show in some lists of the online menus.

Two packs cannot use the same number. If they do, the pack higher in the Mods list keeps it and the
other one is listed under **Mods > About** with the reason.

## 2. Copy this folder

1. Copy `character-pack` into `<game>\UNI2-IM\Packs\` and rename it (for example `my-character`).
2. In `mod.ini`, set `[Mod] Name` and the `[chr028]` section. Rename the section to your number.
3. Put the character's files in the folder, using the game's own paths (list below). Name every
   `chr028` file and folder after your number.
4. Start the game. The character joins the character select.

## 3. What the mod writes for you

From the `[chrNNN]` section, the mod adds the character to these game files:

| Game file | What is added |
|---|---|
| `System\BtlCharaTbl.txt` | the `chara_no[N]` entry and the select-grid cell |
| `grpdat\CSel\CSelAnim.ini` | the select icon, its position and animation |
| `System\BtlCharaTbl_str.ini` | the name, in the game's language |
| `script\Battle_Std.txt`, `script\btl_StdMoveTbl.txt` | room for every character slot (the game reserves 30 and 32) |

The last row is what made characters numbered 30 or higher lose their voices, get stuck in throws
and act strangely. That happens with or without the declaration: if any pack's `BtlCharaTbl.txt`
defines a character past 29, the mod raises both limits.

## 4. The character's files

Paths are relative to the pack folder. `NNN` is your number. The game's own character `chr027`
(Zohar) has every one of these, so it is the best model to copy from.

**Battle (needed to play):**

| Path | What it is |
|---|---|
| `data\chrNNN\chrNNN.ha6`, `_temp.ha6` | frame data and hitboxes |
| `data\chrNNN\chrNNN.pat`, `.cg`, `.lst`, `_temp.lst`, `BaseData.lst` | sprites and animation |
| `data\chrNNN\chrNNN.pal`, `chrNNN_p1.pal` | palettes |
| `data\chrNNN\chrNNN_0.txt` | load order |
| `data\chrNNN\chrNNN_cmd_0.txt`, `chrNNN_mv_0.txt` | commands and move scripts |
| `data\chrNNN\chrNNN_sc_0.txt` | status: HP, damage rates |
| `data\chrNNN\chrNNN_com_0.txt`, `chrNNN_com_ranking_0.txt` | CPU behaviour |
| `data\chrNNN\chrNNN_se_list.txt`, `chrNNN_se_category.txt` | voice and sound lists |
| `se\battle_se\chrNNN\` | voices and sounds |

**Character select:**

| Path | What it is |
|---|---|
| `grpdat\CSel\chara\cs_chrNNN.pat` | the large portrait |
| `data\_csel\chrNNN.pal`, `csel_chrNNN.*` | the select model |
| `grpdat\CSel\csel00.pat` | holds every select icon; add `icon_chrNNN` here, or reuse one with `Icon =` |

**Everything else (optional, the screen shows nothing or a default without it):**

`System\cmd_chrNNN.txt` and `grpdat\command\cmd_chrNNN.txt` (move list), `grpdat\Cockpit\chara\gauge_chrNNN.dds`
(HUD), `grpdat\VsScreen\vs_demo_chrNNN.pat`, `grpdat\Winner\win_ch_chrNNN.pat`,
`grpdat\MainMenuCS\menucha_chrNNN.pat`, `grpdat\CharaColorBar\cb_chrNNN.txt` (palette names),
`data\_coloredit\` (colour customize), `grpdat\Customize\`, `grpdat\Network\` (lobby avatar),
`grpdat\Announce\rc_cname\rc_cname_chrNNN.pat`, `BattleRes\BattleTable\battle_table_chrNNN.txt`
(arcade), `BattleRes\talk\` and `BattleRes\win_mes\` (story and win quotes), `se\winner_message\`,
`se\normal_se\announce\`, `se\charaselect_se\`, `se\mainmenu_se\`, `grpdat\tutorial\chrNNN\`.

Not tested yet: which of these the game cannot start a match without. If the game closes when your
character is picked, send `UNI2-IM\Logs` with the report.

## 5. Limits worth knowing

- **One icon sheet.** Every select icon lives in the single file `grpdat\CSel\csel00.pat`, so two
  packs that each ship their own copy cannot both win. Until that is merged, reuse a game icon with
  `Icon =` when you share a pack.
- **Online.** Both players need the same character pack, the same number and the same files.
  In a room, the character is only used when everyone there has it. Otherwise you play as Hyde; pick
  your character again once everyone has the pack.
- **Old patches.** A game patch picked in the mod's patch list is read before any pack. One that
  carries its own `BtlCharaTbl.txt` (expected of every patch older than 1.40, which predates Zohar)
  hides the added characters while it is active.
