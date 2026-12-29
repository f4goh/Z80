# `CPC_EMUL_WEB` — Émulateur Amstrad CPC 464 / 6128 en Ligne (HTML + CSS + JS)

Émulateur Amstrad CPC complet en **JavaScript pur (ES Modules)**, sans aucune dépendance externe ni étape de compilation.

---

## 1. Lancement rapide

Ouvrez un serveur HTTP local dans le répertoire `CPC_EMUL_WEB` :

```bash
cd CPC_EMUL_WEB
python3 -m http.server 8080
```

Puis ouvrez **http://localhost:8080** dans votre navigateur.

---

## 2. Fonctionnalités incluses

- **CPU Z80** complet (instructions principales, `CB`, `ED`, `DD/IX`, `FD/IY`, interruptions `IM 0/1/2`).
- **Amstrad CPC 6128 (128 Ko)** & **CPC 464 (64 Ko)** avec ROMs intégrées (`OS`, `BASIC`, `AMSDOS`).
- **Chargement rapide en 1 clic** :
  - **🍓 Fruity Frank** (`Fruity Frank.dsk` intégré et lancé automatiquement via `RUN"FRUITY`).
  - **18 Démos Locomotive BASIC** (`EX01` à `EX18`, sélectionnables dans la liste déroulante).
- **Disquettes `.DSK` & Snapshots `.SNA`** :
  - Glisser-déposer ou bouton **Charger .DSK/.SNA**.
  - Bouton **Save .SNA** (format Caprice32 v2 compatible avec `CPCpico56`).
- **Audio PSG AY-3-8912** via WebAudio (bouton **Son: ON/OFF**).
- **Moniteur Z80 & Mini-Assembleur style Woz (`F9`)** :
  - Vue temps réel des registres Z80, drapeaux, désassemblage et puces CPC.
  - Console interactive : `A 8000` (assembleur), `D`, `M`, `R`, `F`, `BREAK`, `IO`, `Z` (pas à pas), `G`, `?`.
  - **3 boutons d'exemples Z80** (`Ex1: OK`, `Ex2: Border`, `Ex3: Fill`) pour tester l'assembleur instantanément.

---

## 3. Contrôles Clavier

| Touche | Action CPC |
|---|---|
| **Clic sur l'écran** | Active la capture clavier |
| **Flèches + Espace** | Flèches CPC + **Joystick 0** (pour *Fruity Frank*) |
| **F9** | Affiche / masque le Moniteur Z80 |
| **Pavé numérique `0–9`** | Touches `F0–F9` du CPC |
