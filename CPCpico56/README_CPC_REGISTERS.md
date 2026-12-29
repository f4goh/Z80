# Registres internes & Carte mémoire de l'Amstrad CPC

Référence rapide des puces internes de l'Amstrad CPC 464 / 6128 pour programmer et déboguer dans le moniteur Z80 (`F9`) de `CPCpico56`.

---

## 1. Carte mémoire & Pagination (Gate Array `#7Fxx`)

Le Z80 adresse 64 Ko (`&0000–&FFFF`). Sur CPC 6128 (128 Ko), la pagination sélectionne les banques RAM et les ROMs inférieure (`&0000–&3FFF`) et supérieure (`&C000–&FFFF`) :

| Plage | Rôle par défaut | Notes |
| :--- | :--- | :--- |
| `&0000–&3FFF` | **ROM Inférieure** (OS / BIOS) | Désactivable via Gate Array bit 2 (`&80..&8F`) |
| `&4000–&7FFF` | **RAM** (16 Ko) | Zone libre pour vos programmes (`MEMORY &7FFF` puis `&8000`) |
| `&8000–&BFFF` | **RAM** (16 Ko) | Variables BASIC / Firmware en haut (`&A6FC–&BFFF`) |
| `&C000–&FFFF` | **RAM Vidéo** (16 Ko) / **ROM Supérieure** | En lecture : ROM BASIC (ou AMSDOS `#07`), en écriture : RAM vidéo |

---

## 2. Gate Array (`#7Fxx` en écriture)

Le Gate Array est sélectionné quand le bit 15 de l'adresse I/O = `0` et bit 14 = `1` (`#7Fxx`). Les 2 bits de poids fort de la donnée choisissent la fonction :

| Valeur écrite | Fonction | Détails |
| :--- | :--- | :--- |
| `000p pppp` (`#00–#10`) | **Sélection Pen** | `0..15` = encres, `16` (`#10`) = bordure |
| `010c cccc` (`#40–#5F`) | **Couleur Hardware** | Assigne une des 27 couleurs hardware (`0..31`) au pen sélectionné |
| `100x ULRM` (`#80–#9F`) | **Mode & ROMs** | Bits 0..1 = Mode (`0`=160×200 16c, `1`=320×200 4c, `2`=640×200 2c), Bit 2 = Lower ROM OFF, Bit 3 = Upper ROM OFF |
| `110x xBBB` (`#C0–#FF`) | **Banque RAM 128K** | Sur CPC 6128, sélectionne la configuration des 64 Ko étendus |

---

## 3. CRTC HD6845 (`#BCxx` index, `#BDxx` donnée)

| Registre | Nom | Rôle principal |
| :--- | :--- | :--- |
| `R0` | Horizontal Total | Largeur totale d'une ligne en caractères (défaut `63`) |
| `R1` | Horizontal Displayed | Nombre de caractères affichés par ligne (défaut `40`, soit 80 octets) |
| `R2` | Horizontal Sync Pos | Position du signal HSYNC (décalage horizontal, défaut `46`) |
| `R4` | Vertical Total | Nombre de lignes de caractères par trame (défaut `38`) |
| `R6` | Vertical Displayed | Nombre de lignes de caractères affichées (défaut `25`) |
| `R7` | Vertical Sync Pos | Position VSYNC (décalage vertical, défaut `30`) |
| `R9` | Max Raster Address | Hauteur d'un caractère en scanlines - 1 (défaut `7`, soit 8 lignes) |
| `R12 / R13` | Display Start Addr | Adresse de début d'écran vidéo (défaut `&3000` → `&C000`) |

---

## 4. PPI 8255 (`#F4xx–#F7xx`)

| Port | Rôle |
| :--- | :--- |
| `#F4xx` (Port A) | Bus données vers/depuis le **PSG AY-3-8912** (registre ou valeur) |
| `#F5xx` (Port B) | Entrée : Bit 0 = **VSYNC**, Bits 1..3 = nom constructeur, Bit 4 = 50/60 Hz, Bit 6 = Printer Ready |
| `#F6xx` (Port C) | Bits 0..3 = ligne matrice clavier/joystick (`0..9`), Bit 4 = Moteur K7, Bit 5 = Write K7, Bits 6..7 = Contrôle PSG (`#C0` Latch Reg, `#80` Write Data, `#40` Read Data, `#00` Inactif) |
| `#F7xx` (Control) | Configuration direction des ports A/B/C |

---

## 5. PSG AY-3-8912 (`16` registres via PPI)

| Registre | Rôle |
| :--- | :--- |
| `R0 / R1` | Période 12 bits **Canal A** (Fin / Brut) |
| `R2 / R3` | Période 12 bits **Canal B** |
| `R4 / R5` | Période 12 bits **Canal C** |
| `R6` | Période du générateur de bruit (5 bits) |
| `R7` | **Mixer** (actif bas : bits 0..2 = Tone A/B/C, bits 3..5 = Noise A/B/C, bit 6 = Port A I/O clavier) |
| `R8 / R9 / R10` | Volume **Canal A / B / C** (`0..15`, bit 4 = enveloppe) |
| `R11 / R12` | Période d'enveloppe 16 bits |
| `R13` | Forme d'enveloppe (`0..15`) |
| `R14` | **Port A du PSG** : lecture de la ligne clavier/joystick sélectionnée par PPI Port C bits 0..3 |

---

## 6. FDC µPD765 (`#FB7E` / `#FB7F`) & Moteur (`#FA7E`)

- `#FA7E` : écriture bit 0 = **Moteur disquette** ON (`1`) / OFF (`0`).
- `#FB7E` : lecture **Main Status Register** (`MSR`).
- `#FB7F` : lecture/écriture **Data Register** (commandes/données/résultats FDC).

---

## 7. Routines Firmware Amstrad CPC utiles (`CALL`)

| Adresse | Nom | Rôle |
| :--- | :--- | :--- |
| `&BB5A` | `TXT OUTPUT` | Affiche le caractère dans `A` |
| `&BB18` | `KM WAIT CHAR` | Attend une touche et la retourne dans `A` |
| `&BC0E` | `SCR SET MODE` | Change le mode vidéo (`A = 0, 1, 2`) |
| `&BC32` | `SCR SET INK` | Définit l'encre `A` aux couleurs `B`, `C` |
| `&BC38` | `SCR SET BORDER` | Définit la couleur de bordure (`B`, `C`) |
| `&BD19` | `MC WAIT FLYBACK` | Attend le retour trame (**VSYNC**) |
| `&BD34` | `MC SOUND REGISTER` | Écrit `C` dans le registre PSG `A` |
