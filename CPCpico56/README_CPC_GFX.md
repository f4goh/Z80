# Amstrad CPC — Graphismes & Mémoire Vidéo Entrelacée (`&C000–&FFFF`)

Sur Amstrad CPC, l'écran n'est **pas** stocké ligne par ligne de haut en bas comme sur un PC ou un Oric. Il utilise une **mémoire vidéo entrelacée par blocs de 8 lignes** (héritée du contrôleur CRT **Motorola MC6845 / HD6845**) occupant 16 Ko de `&C000` à `&FFFF`.

---

## 1. Pourquoi l'affichage est-il entrelacé en 8 banques ?

Le CRTC 6845 gère l'écran en **lignes de caractères** (`R6 = 25` lignes de caractères par défaut) et en **lignes de balayage** à l'intérieur de chaque caractère (`R9 = 7`, soit 8 scanlines `0..7` par caractère).

À chaque ligne de caractères (`row = 0..24`), le CRTC incrémente son adresse mémoire `MA` de `80` octets (`R1 = 40` mots de 16 bits = `80` octets/ligne).  
À l'intérieur d'un caractère, le compteur de scanline `RA` (`0..7`) pilote les bits **A11..A13** du bus d'adresse vidéo (`+2048` = `+&0800` par scanline) :

```
Adresse(row, line, col) = &C000 + (row * 80) + (line * &0800) + col
```

Où :
- `row` = `0..24` (ligne de caractère, 8 pixels de haut)
- `line` = `0..7` (ligne verticale à l'intérieur du caractère)
- `col` = `0..79` (octet horizontal, toujours 80 octets par ligne quel que soit le Mode !)

### Schéma mémoire (`&C000–&FFFF`, 16 Ko)

| Plage d'adresses | Scanline (`RA`) | Contenu |
|---|---|---|
| `&C000 – &C7CF` | `line = 0` | Scanlines `0, 8, 16, ..., 192` |
| `&C800 – &CFCF` | `line = 1` | Scanlines `1, 9, 17, ..., 193` |
| `&D000 – &D7CF` | `line = 2` | Scanlines `2, 10, 18, ..., 194` |
| `&D800 – &DFCF` | `line = 3` | Scanlines `3, 11, 19, ..., 195` |
| `&E000 – &E7CF` | `line = 4` | Scanlines `4, 12, 20, ..., 196` |
| `&E800 – &EFCF` | `line = 5` | Scanlines `5, 13, 21, ..., 197` |
| `&F000 – &F7CF` | `line = 6` | Scanlines `6, 14, 22, ..., 198` |
| `&F800 – &FFCF` | `line = 7` | Scanlines `7, 15, 23, ..., 199` |

> **Remarque importante :** Chaque bloc de `2048` octets (`&0800`) contient `25 * 80 = 2000` octets visibles, suivis de `48` octets inutilisés (`&C7D0–&C7FF`, etc.) qui servent souvent aux jeux pour stocker des variables ou des tables sans impacter l'écran !

---

## 2. Passage à la ligne suivante en Assembleur Z80 (`NEXT_LINE`)

Pour descendre d'un seul pixel (`y -> y + 1`) depuis une adresse `HL` :

1. Ajouter `&0800` à `HL` (`H = H + 8`).
2. Si le résultat ne déborde pas hors de `&FFFF` (pas de retenue, `JR NC, ok`), on est dans le même bloc de caractère.
3. Sinon (on était sur `line = 7`, donc `y` passe à la ligne de caractère suivante), ajouter `&C050` à `HL` (`HL = HL + &C050`, modulo 65536, ce qui revient à soustraire `7 * &0800` et ajouter `80` octets !).

```z80
; Entrée : HL = adresse écran actuelle
; Sortie : HL = adresse 1 pixel plus bas
NEXT_LINE:
    LD A, H
    ADD A, &08
    LD H, A
    RET NC          ; Toujours dans la même ligne de caractère (0..7)
    LD BC, &C050    ; Sinon: -8*&0800 + 80 octets = +&C050 (16-bit)
    ADD HL, BC
    RET
```

---

## 3. Les 3 Modes Graphiques (Gate Array)

La largeur mémoire est **toujours de 80 octets par ligne** (soit `16 000` octets affichés pour `200` lignes). Ce qui change est le nombre de pixels codés par octet :

| Mode | Résolution | Couleurs | Pixels / octet | Codage des bits dans 1 octet (`b7..b0`) |
|---|---|---|---|---|
| **Mode 0** | `160 × 200` | 16 (`0..15`) | **2 pixels** | Entrelacés : `P0=[b1,b5,b3,b7]`, `P1=[b0,b4,b2,b6]` |
| **Mode 1** | `320 × 200` | 4 (`0..3`) | **4 pixels** | `P0=[b3,b7]`, `P1=[b2,b6]`, `P2=[b1,b5]`, `P3=[b0,b4]` |
| **Mode 2** | `640 × 200` | 2 (`0..1`) | **8 pixels** | Linéaire : `b7` = gauche ... `b0` = droite |

### Astuce : pourquoi les bits sont-ils mélangés en Modes 0 et 1 ?
Le **Gate Array** lit les octets à une fréquence fixe et utilise des registres à décalage identiques pour les 3 modes. En Mode 1, les 4 bits hauts (`b7..b4`) fournissent le bit 0 des 4 pixels, et les 4 bits bas (`b3..b0`) fournissent le bit 1. C'est pour cela qu'en Mode 0, un octet rempli de `&FF` affiche deux pixels de couleur **15** (`1111`), tandis que `&AA` (`10101010`) affiche deux pixels de couleur **5** ou **10** selon les poids !

---

## 4. Scrolling Hardware & Overscan (CRTC R1, R6, R12, R13)

- **`R12 / R13` (Display Start Address)** : permet de déplacer l'origine de l'écran n'importe où dans la RAM (double buffering entre `&C000` et `&4000` ou scrolling fluide horizontal/vertical).
  - Bits `13..12` de `R12` : banque 16 Ko (`3` = `&C000`, `1` = `&4000`, `2` = `&8000`, `0` = `&0000`).
  - Bits `9..0` (`R12` bas + `R13`) : offset en mots de 2 octets (`0..1023`).
- **`R1` (Horizontal Displayed)** et **`R6` (Vertical Displayed)** : permettent d'agrandir la zone d'affichage jusqu'à 32 Ko (`overscan` en `R1=48`, `R6=34` sur 2 écrans contigus `&0000–&7FFF` ou `&8000–&FFFF`).
