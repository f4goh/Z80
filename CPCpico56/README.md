# Émulateur Amstrad CPC 464 / 6128 — `CPCpico56` (RP2040 VGA 12 bits, sans PSRAM)

Portage de l'émulateur **Amstrad CPC (Caprice32 / `frank-cpc`)** pour la carte **RP2040 `carte_pico56`** (issue du projet matériel [**pico-56**](https://github.com/visrealm/pico-56) : VGA 12 bits RGB `4-4-4`, Dual PWM Mono, Clavier PS/2, Manette NES, lecteur MicroSD `SPI0`), **sans PSRAM**.

### Documentation associée
- **[README_MONITOR_Z80.md](file:///home/alecren/Documents/oric/CPCpico56/README_MONITOR_Z80.md)** : Guide complet du Moniteur, Désassembleur & Mini-Assembleur **Z80** (`F9`) + Snapshots `.SNA`.
- **[README_Z80_GUIDE.md](file:///home/alecren/Documents/oric/CPCpico56/README_Z80_GUIDE.md)** : Mémo des mnémoniques **Z80** et exemples pratiques autour de l'Amstrad CPC.
- **[README_CPC_GFX.md](file:///home/alecren/Documents/oric/CPCpico56/README_CPC_GFX.md)** : Architecture graphique CPC (**mémoire vidéo entrelacée `&C000–&FFFF`**, CRTC 6845, Modes 0/1/2).
- **[README_CPC_REGISTERS.md](file:///home/alecren/Documents/oric/CPCpico56/README_CPC_REGISTERS.md)** : Référence des registres internes de l'Amstrad CPC (Gate Array, CRTC 6845, PPI 8255, PSG AY-3-8912, FDC, Firmware).

---

## 1. Caractéristiques principales

- **Amstrad CPC 6128 (128 Ko) & CPC 464 (64 Ko)** sans PSRAM :
  - Z80A, **CRTC 6845**, **Gate Array** (modes 0/1/2, palette 27 couleurs), **PPI 8255**, **PSG AY-3-8912**, **FDC µPD765**.
  - ROMs (`cpc6128.rom`, `cpc464.rom`, `amsdos.rom`) intégrées en **Flash** (démarrage immédiat sans carte SD).
- **Disquettes `.DSK`, Cassettes `.CDT` & Snapshots `.SNA`** :
  - **Chargement rapide en Flash** (menu `F10`, sans carte SD) : **Fruity Frank** (`FRUITY.DSK`) + **18 démonstrations BASIC Locomotive** (`EX01`..`EX18`).
  - **Disquettes `.DSK`** (Standard & Extended) : lecture piste par piste depuis la carte MicroSD (`~6 Ko` de cache en SRAM).
  - **Cassettes `.CDT`** : lecture en streaming (`1 Ko` de cache en SRAM) + **Fast-Load** automatique du firmware Amstrad.
  - **Snapshots `.SNA`** (Caprice32 v2) : sauvegarde et chargement rapide (`/cpc/QUICK.SNA` via `F10`, navigateur `F11`, ou commandes `SNS`/`SNL` dans le moniteur `F9`).
- **Vidéo VGA 12 bits (`PIO0`, `640×480 @ 60 Hz` doublé `320×240`)** :
  - Synchronisation VBlank `5/6` (`50 Hz` PAL exact sur `60 Hz` VGA) + mode **Fast Render (25fps vidéo / 50Hz CPU+Audio)** activable dans `F10` pour une vitesse 100% temps réel sur RP2040.
  - Moniteur **Couleur**, **Vert Phosphore (GT64/GT65)** ou **Niveaux de gris** sélectionnable dans le menu `F10`.
- **Audio Dual PWM Mono (`GPIO 20 & 21`)** :
  - Sortie **AY-3-8912 Mono** à `31 469 Hz` sur les deux voies PWM, avec réglage volume et filtre DC.
- **Manette NES unique (`PIO1`, `GPIO 22/26/27`)** :
  - Mappée directement sur le **Joystick 0** du CPC (Haut/Bas/Gauche/Droite + Feu 1 = `A`, Feu 2 = `B`).

---

## 2. Brochage GPIO (`carte_pico56` RP2040)

| Fonction | GPIO RP2040 | Détails |
| :--- | :---: | :--- |
| **VGA Sync (`PIO0`)** | `0, 1` | `HSYNC=0`, `VSYNC=1` |
| **VGA RGB 12 bits (`PIO0`)** | `2..13` | 4 bits par composante (`B`, `G`, `R`) |
| **Clavier PS/2 (`PIO1`)** | `14, 15` | `DATA=14`, `CLK=15` (QWERTY + Pavé numérique) |
| **Carte MicroSD (`SPI0`)** | `16..19` | `MISO=16`, `CS=17`, `SCK=18`, `MOSI=19` |
| **Audio Dual PWM Mono** | `20, 21` | Signal mono identique sur les deux voies |
| **Manette NES (`PIO1`)** | `22, 26, 27` | `CLK=22`, `LATCH=26`, `DATA1=27` |
| **LED d'activité** | `25` | Clignotement 1 Hz (activité Core 0) |

---

## 3. Raccourcis & Utilisation Disquettes / Cassettes

| Touche / Combinaison | Action |
| :--- | :--- |
| **F9** | Ouvre / ferme le **Moniteur & Désassembleur Z80** |
| **F10** ou **Select + Start** (NES) | Ouvre / ferme le **Menu de Configuration OSD** |
| **F11** | Ouvre / ferme le **Navigateur MicroSD** (`/cpc` ou `/` : `.DSK`, `.CDT`) |
| **F12** | **Reset** de l'Amstrad CPC |
| **Pavé numérique `0–9`** | Touches `F0–F9` du CPC ; `+`, `-`, `*`, `/`, `.`, `Entrée` utilisables |
| **Alt G/D** / **Insert** | Touche `COPY` du CPC |
| **Suppr** | Touche `CLR` du CPC |

### Charger une disquette (`.DSK`) ou une cassette (`.CDT`)
- **Disquette (`.DSK`)** : Ouvrez le navigateur (`F11`), sélectionnez le `.DSK` avec `Entrée`, puis tapez `CAT` (ou `RUN"NOM`) sous BASIC.
- **Cassette (`.CDT`)** : Sélectionnez le `.CDT` avec `F11` (la lecture se lance automatiquement), puis tapez `|TAPE` suivi de `RUN"` (ou `CTRL + Entrée` sur CPC 464). Vous pouvez contrôler `Play/Stop` et `Rewind` dans le menu `F10`.

---

## 4. Compilation et Flashage (PlatformIO)

```bash
cd CPCpico56
pio run
```

- Firmware généré : [cpc_pico56_vga.uf2](file:///home/alecren/Documents/oric/CPCpico56/cpc_pico56_vga.uf2)
- Maintenez **BOOTSEL** en branchant le Raspberry Pi Pico puis copiez `cpc_pico56_vga.uf2` sur le lecteur `RPI-RP2`.
