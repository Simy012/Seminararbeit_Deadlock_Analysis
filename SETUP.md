# Setup

Diese Datei beschreibt das Setup zum Verwenden des CPROVERS Deadlock-Analyse-Tools von dem offiziellen cbmc Branch.

Als Umgebung habe ich WSL Ubuntu 22.04 unter Windows installiert.

## Ausgeführte Befehle

### 1. Tools updaten / installieren

```bash
sudo apt update
sudo apt install -y build-essential git flex bison cmake curl wget python3
```

### 2. Ordner anlegen und Repository klonen

```bash
mkdir -p ~/Studium/Seminar
cd ~/Studium/Seminar

git clone https://github.com/diffblue/cbmc.git
cd cbmc
```

### 3. In den richtigen Branch auschecken

```bash
git switch rebased-deadlock-analysis
```

### 4. Abhängigkeit herunterladen

```bash
make minisat2-download
```

### 5. Veraltete Makefiles updaten

Bei Bison 3.8.x kann es zu Fehlern kommen, weil ältere Makefiles `.hpp`-Header umbenennen, obwohl die generierten C++-Dateien weiterhin `.hpp` einbinden. In den folgenden betroffenen Makefiles müssen die Parser-Regeln angepasst werden.

Für `src/ansi-c/Makefile`:

```make
ansi_c_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyansi_c -d --defines=ansi_c_y.tab.h parser.y -o $@

ansi_c_y.tab.h: ansi_c_y.tab.cpp
	@test -f ansi_c_y.tab.h
```

Für `src/xmllang/Makefile`:

```make
xml_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyxml -d --defines=xml_y.tab.h parser.y -o $@

xml_y.tab.h: xml_y.tab.cpp
	@test -f xml_y.tab.h
```

Für `src/jsil/Makefile`:

```make
jsil_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjsil -d --defines=jsil_y.tab.h parser.y -o $@

jsil_y.tab.h: jsil_y.tab.cpp
	@test -f jsil_y.tab.h
```

Für `src/json/Makefile`:

```make
json_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjson -d --defines=json_y.tab.h parser.y -o $@

json_y.tab.h: json_y.tab.cpp
	@test -f json_y.tab.h
```

### 6. CBMC bauen

```bash
cd ~/Studium/Seminar/cbmc/src
make -j2
```

### 7. `goto-cc` und `goto-instrument` testen

```bash
./src/goto-cc/goto-cc --help
./src/goto-instrument/goto-instrument --help
```

### 8. Testskript kompilieren

```bash
~/Studium/Seminar/cbmc/src/goto-cc/goto-cc my_deadlock_test.c -o my_deadlock_test.o
```

### 9. Deadlock-Analyse starten

```bash
~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument my_deadlock_test.o --show-deadlocks
```
