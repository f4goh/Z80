# Guide Z80 & Mnémoniques Pratiques pour Amstrad CPC

Ce mémo est conçu pour reprendre rapidement la main sur le **Zilog Z80** (3,3 MHz / 4 MHz sur CPC) et le tester directement dans le **moniteur style Woz (`F9`)** de `CPCpico56` ou de `CPC_EMUL_WEB`.

---

## 1. Les Registres du Z80

Le Z80 possède **deux jeux de registres** (`principal` et `alternatif '`), plus deux registres d'index 16 bits (`IX`, `IY`) :

| Jeu principal | Jeu alternatif | Rôle |
|---|---|---|
| `AF` (`A` + Flags `F`) | `AF'` | Accumulateur 8 bits + Drapeaux (`S Z - H - P/V N C`) |
| `BC` (`B`, `C`) | `BC'` | Compteur (`DJNZ`, `LDIR`) / Port I/O 16 bits (`OUT (C),r`) |
| `DE` (`D`, `E`) | `DE'` | Pointeur destination (`LDIR`), données 16 bits |
| `HL` (`H`, `L`) | `HL'` | Pointeur mémoire principal (`(HL)`), arithmétique 16 bits |
| `IX`, `IY` | — | Pointeurs indexés (`LD A,(IX+d)`), utilisés par le Firmware CPC |
| `SP` | — | Stack Pointer (Pointeur de pile, vers `&BFF8` par défaut) |
| `PC` | — | Program Counter (Adresse d'exécution courante) |
| `I`, `R` | — | Vecteur d'interruption (`IM 2`) & Compteur de rafraîchissement |

---

## 2. Mnémoniques Essentiels par Catégorie

### Chargement et Transfert (`LD`, `EX`, `LDIR`)
```z80
LD A, &42        ; Charge immédiat 8 bits dans A
LD HL, &C000     ; Charge adresse 16 bits dans HL
LD A, (HL)       ; Lit l'octet pointé par HL
LD (HL), A       ; Écrit A à l'adresse pointée par HL
LD A, (IX+4)     ; Lecture indexée (déplacement signé -128..+127)
EX DE, HL        ; Échange DE et HL en 4 cycles
EXX              ; Échange BC/DE/HL avec BC'/DE'/HL'
LDIR             ; Copie BC octets de (HL) vers (DE) en boucle !
```

### Arithmétique & Logique
```z80
INC A / DEC B    ; +1 / -1 (attention : INC/DEC 16 bits ne modifie pas les flags !)
ADD A, B         ; A = A + B
ADD HL, BC       ; HL = HL + BC (16 bits, modifie C mais pas Z)
SUB &10          ; A = A - &10
CP &20           ; Compare A avec &20 (met à jour Z et C sans modifier A)
AND &0F / OR &80 / XOR A  ; XOR A met A=0 et C=0 en 1 octet !
```

### Rotations & Bits (très utiles pour l'écran CPC)
```z80
RLCA / RRCA      ; Rotation 8 bits de A à gauche / droite
SLA A / SRL A    ; Décalage arithmétique / logique (divise ou multiplie par 2)
BIT 7, A         ; Teste le bit 7 (Z=1 si bit=0)
SET 0, (HL)      ; Force le bit 0 de l'octet (HL) à 1
RES 3, B         ; Force le bit 3 de B à 0
```

### Sauts, Boucles & Sous-programmes
```z80
JP &BB5A         ; Saut absolu
JR NZ, loop      ; Saut relatif (-128..+127) si Z=0 (plus court et rapide)
DJNZ loop        ; Décrémente B et saute si B != 0 (boucle idéale !)
CALL &BB5A       ; Appel de sous-programme (empile PC)
RET              ; Retour de sous-programme (dépile PC)
```

### Entrées / Sorties (Gate Array, CRTC, PPI, PSG)
Sur CPC, le bus d'adresse entier (`BC`) est décodé pour les périphériques :
```z80
LD BC, &7F10     ; Sélectionne le registre Border du Gate Array
OUT (C), C
LD A, &4B        ; Couleur Hardware Bleu Ciel (&4B)
OUT (C), A       ; Applique la couleur !
```

---

## 3. Vecteurs Firmware Amstrad CPC les Plus Utiles

| Adresse | Nom Firmware | Rôle | Entrée |
|---|---|---|---|
| `&BB5A` | `TXT OUTPUT` | Affiche un caractère ASCII à l'écran | `A` = caractère |
| `&BB75` | `TXT SET CURSOR` | Positionne le curseur texte | `H` = col (1..80), `L` = lig (1..25) |
| `&BB18` | `KM WAIT CHAR` | Attend une touche clavier | Sortie : `A` = ASCII |
| `&BB09` | `KM READ CHAR` | Lit une touche sans bloquer | `Carry=1` si touche dans `A` |
| `&BC0E` | `SCR SET MODE` | Change le mode graphique | `A` = `0`, `1` ou `2` |
| `&BC32` | `SCR SET INK` | Change une encre (palette) | `A`=encre, `B`=coul1, `C`=coul2 |
| `&BC38` | `SCR SET BORDER` | Change la couleur du bord | `B`=coul1, `C`=coul2 |
| `&BD19` | `MC WAIT FLYBACK` | Attend la VSYNC (50 Hz) | Aucune |

---

## 4. Exemples Pratiques à Taper dans le Moniteur (`F9`)

Dans le moniteur `F9` (`CPCpico56` et `CPC_EMUL_WEB`), tapez `A 8000` pour assembler directement en RAM à `&8000`, puis `G 8000` (ou `CALL &8000` en BASIC). Tapez une ligne vide pour quitter le mode assemblage.

### Exemple 1 : Afficher `"OK"` via le Firmware (`&BB5A`)
```
A 8000
LD A, 4F
CALL BB5A
LD A, 4B
CALL BB5A
RET
```
Puis exécutez `G 8000` (ou en BASIC : `CALL &8000`).

### Exemple 2 : Changer le Border en Rouge Vif (Gate Array `&7F`)
```
A 8100
LD BC, 7F10
OUT (C), C
LD A, 4C
OUT (C), A
RET
```

### Exemple 3 : Remplir la 1ère scanline écran (`&C000`, 80 octets) avec `LDIR`
```
A 8200
LD HL, C000
LD DE, C001
LD BC, 004F
LD (HL), FF
LDIR
RET
```

### Exemple 4 : Barre multicolore rapide (attente VSYNC `&BD19` + Border)
```
A 8300
LD B, 10
CALL BD19
LD DE, 7F10
LD C, E
OUT (C), C
LD A, 40
ADD A, B
OUT (C), A
DJNZ 8302
RET
```
*(Astuce : dans le moniteur Woz, utilisez les adresses hexadécimales sans préfixe ou avec `$`/`&` selon la syntaxe du moniteur — le mini-assembleur de `CPCpico56` accepte les valeurs hexadécimales directes comme `8000`, `4F`, `BB5A`.)*
