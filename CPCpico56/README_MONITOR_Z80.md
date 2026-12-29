# Guide du Moniteur & Mini-Assembleur Z80 (`F9`) — `CPCpico56`

Le moniteur intégré de `CPCpico56` (accessible à tout moment via **`F9`**) propose un **désassembleur Z80 complet** (opcodes principaux, `CB`, `ED`, `DD/IX`, `FD/IY`, `DDCB/FDCB`), un **mini-assembleur Z80 interactif**, des **points d'arrêt** et l'inspection des puces du CPC.

---

## 1. Commandes du Moniteur

### Registres & Exécution
- `R` : affiche `PC`, `SP`, `AF`, `BC`, `DE`, `HL`, `IX`, `IY`, les flags `SZ-H-PNC`, `IM` et `IFF1`.
- `R PC=8000 AF=4100 HL=C000` : modifie un ou plusieurs registres (`PC`, `SP`, `AF`, `BC`, `DE`, `HL`, `IX`, `IY`, `A`).
- `Z` *(ou `STEP`)* : exécute **1 instruction Z80** et affiche le nouvel état.
- `G [addr]` : reprend l'émulation (optionnellement à partir de `addr`).
- `X` *(ou `Q` ou `F9`)* : quitte le moniteur et reprend l'émulation.
- `BREAK <addr>` : pose un point d'arrêt sur `PC` (max 8). Ex : `BREAK 8005`.
- `BK` : liste les points d'arrêt actifs et leur compteur.
- `DEL [id]` : supprime le point d'arrêt `id` (ou tous si `id` est omis).
- `RESET` : Reset de l'Amstrad CPC.

### Mémoire, Désassemblage & Assemblage
- `M [deb [fin]]` : dump hexadécimal + ASCII. Ex : `M C000` ou `M 0000 003F`.
- `D [addr]` : désassemble 14 instructions Z80. Ex : `D 0000` (puis `D` seul pour la suite).
- `A <addr> [instr]` : entre dans le **Mini-Assembleur Z80** à `addr` (ligne vide ou `ESC` pour sortir).
- `> <addr> <b1> [b2...]` *(ou `W`)* : écrit des octets.
- `F <deb> <fin> <val>` : remplit une zone mémoire. Ex : `F C000 FFFF FF`.
- `T <deb> <fin> <dest>` : copie une zone mémoire.
- `C <deb> <fin> <dest>` : compare deux zones mémoire.
- `H <deb> <fin> <b1>...` : recherche une séquence d'octets.
- `BANK [cpu|ram|rom]` : choisit la vue mémoire.

### Inspection Puces & Snapshots `.SNA`
- `IO` : état du **Gate Array** (`PEN`, `CFG`, `ROM`, `MODE`), **CRTC 6845** (`R1`, `R6`, `R12/13`), **PPI 8255**, **PSG AY-3-8912** et **FDC**.
- `SNS [chemin]` : sauvegarde un snapshot `.SNA` sur la carte SD (par défaut `/cpc/QUICK.SNA`).
- `SNL [chemin]` : charge un snapshot `.SNA` depuis la carte SD (par défaut `/cpc/QUICK.SNA`).
- `?` *(ou `? 1`, `? 2`, `? 3`)* : aide paginée avec exemples.

---

## 2. Exemples pratiques en Assembleur Z80 (à taper avec `A 8000`)

La zone `$8000–$9FFF` (`&8000` = `32768`) est libre sous BASIC CPC après un `MEMORY &7FFF`.

### Exemple 1 : Afficher `'A'` à l'écran via le Firmware (`&BB5A` = `TXT OUTPUT`)
Dans le moniteur (`F9`), tapez :
```text
A 8000
LD A,#41
CALL #BB5A
RET
```
*(Appuyez sur Entrée sur une ligne vide pour sortir de l'assembleur, puis `X` pour revenir au BASIC, et lancez `CALL &8000` !)*

---

### Exemple 2 : Changer la couleur de la bordure via le Gate Array (`#7Fxx`)
```text
A 8000
LD BC,#7F10
OUT (C),C
LD A,#4C
OUT (C),A
RET
```
*(Couleur `#4C` = Rouge vif sur le Gate Array. Note : `OUT (C),r` s'encode en `ED` ; si besoin vous pouvez aussi écrire les octets `ED 49` avec `> 8003 ED 49` ou utiliser `CALL #BC38` du Firmware !)*

Plus simple encore via le Firmware **`SCR SET BORDER` (`&BC38`)** :
```text
A 8000
LD B,#06
LD C,#06
CALL #BC38
RET
```
Lancez `CALL &8000` sous BASIC : la bordure passe au rouge (`6`) !

---

### Exemple 3 : Remplir l'écran vidéo (`&C000–&FFFF`) avec un motif
```text
A 8000
LD HL,#C000
LD DE,#C001
LD BC,#3FFF
LD (HL),#FF
LDIR
RET
```
Lancez `CALL &8000` : tout l'écran se remplit instantanément !

---

### Exemple 4 : Jouer une note sur le PSG AY-3-8912 via le PPI (`&BD34` ou direct)
Via le Firmware **`SOUND QUEUE` (`&BCAA`)** ou directement sur le port `#F4xx`/`#F6xx` (voir [README_CPC_REGISTERS.md](file:///home/alecren/Documents/oric/CPCpico56/README_CPC_REGISTERS.md)) :
```text
A 8000
LD BC,#F407
LD DE,#F6C0
LD A,#3E
...
```
Ou plus simplement avec **`MC SOUND REGISTER` (`&BD34`)** : `A` = registre PSG (`0..13`), `C` = valeur :
```text
A 8000
LD A,#00
LD C,#FE
CALL #BD34
LD A,#07
LD C,#FE
CALL #BD34
LD A,#08
LD C,#0F
CALL #BD34
RET
```
Lancez `CALL &8000` : le canal A du PSG émet une note continue ! (Pour couper : `SOUND 1,0,1` en BASIC ou `LD A,#08 : LD C,#00 : CALL #BD34`).

---

### Exemple 5 : Déboguer pas-à-pas avec `BREAK` et `Z`
1. Assemblez l'Exemple 1 en `$8000`.
2. Posez un point d'arrêt : `BREAK 8002`.
3. Quittez le moniteur (`X`) et tapez `CALL &8000` sous BASIC.
4. L'émulateur s'arrête sur `CALL #BB5A` et ouvre le moniteur : tapez `R` pour voir `A=41`, puis `Z` pour pas-à-pas, puis `DEL` + `G`.
