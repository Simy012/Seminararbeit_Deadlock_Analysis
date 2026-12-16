# Statische Deadlock-Analyse mit CPROVER

Diese README erklärt die statische Deadlock-Analyse mit CPROVER anhand von drei C/Pthreads-Beispielen und zeigt deren Funktionsweise und Grenzen.

Verwendet wird der `rebased-deadlock-analysis`-Branch im [CBMC/CPROVER-Repository](https://github.com/diffblue/cbmc). Grundlage der fachlichen Beschreibung ist das Paper **„Sound Static Deadlock Analysis for C/Pthreads“**.

Das Tool arbeitet **statisch**: Es muss keine konkrete Thread-Ausführung stattfinden. Die Beispiele zeigen die Idee der Analyse; erwartete Ergebnisse sind nicht mit einer bereits ausgeführten Messung des Branches gleichzusetzen.

---

# 1. Motivation - Was ist ein Deadlock?

Ein **Deadlock** beschreibt einen Zustand, in dem mehrere Threads aufgrund gegenseitiger Abhängigkeiten von Ressourcen in einem unauflösbaren Wartezustand verharren, wodurch die Fortsetzung ihrer Ausführung verhindert wird.

- **Warum statisch?**
  - Ein Deadlock tritt nur bei einem bestimmten Thread-Schedule auf.
  - Auch 100 % Zeilenabdeckung im Test findet ihn nicht zuverlässig.
  - Eine statische Analyse betrachtet **alle** Schedules auf einmal, ohne das Programm auszuführen.


# Beispiel 1: Vertauschte Lock-Reihenfolge

**Kernaussage:** Zwei Threads erwerben dieselben Mutexes in unterschiedlicher Reihenfolge.


```c
#include <pthread.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread1(void *arg)
{
    pthread_mutex_lock(&mutex1);        // hält: {}
    pthread_mutex_lock(&mutex2);        // hält{mutex1} => Kante mutex1 -> mutex2
    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);
    return NULL;
}

int main(void)
{
    pthread_t tid;
    pthread_create(&tid, NULL, thread1, NULL);

pthread_mutex_lock(&mutex2);            // hält: {}
    pthread_mutex_lock(&mutex1);        // hält{mutex2} => Kante mutex2 -> mutex1
    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);
    
    pthread_join(tid, NULL);
    return 0;
}
```

### Deadlock-Ausführung:

```text

Main-Thread                 Thread 1
    |                           |
    |--- Create Thread 1 ------>|
    |--- lock(mutex2)           |
    |                           |--- lock(mutex1)
    |--- fordert mutex1 an      |
    |    (wartet)               |
    |                           |--- fordert mutex2 an
    |                           |    (wartet)
    |                           |
    X         DEADLOCK          X
```

Beide Threads warten auf ein Mutex, das der jeweils andere hält. Diese Ausführung kommt nicht mehr voran.

## Sicht der Analyse



```text
mutex1 ──────▶ mutex2
   ▲              │
   └──────────────┘

Zyklus -> Daedlock-Kandidat
```

- Knoten = Lock-Objekte
- Kante `a → b` bedeutet: Ein Thread **fordert `b` an, während er `a` (möglicherweise) hält**
- **Zyklus** im Graphen → potenzieller Deadlock

**Ergebnis:** Der Lock Graph enthält einen Zyklus. Die beiden Lock-Operationen können gleichzeitig erreichbar sein; es gibt keinen gemeinsamen Schutz-Lock und keine Join-Reihenfolge, die sie ausschließt. Der Zyklus bleibt daher ein potenzieller Deadlock.

**Tool-Ausgabe:**
<img src="images/example_1_output.png" width="400"/>

---

# 2. Aufbau des Analyse-Tools

```mermaid
flowchart TD
    A[C/Pthreads-Programm] --> B[Vorverarbeitung + ICFA]
    B --> C[Dependency Analysis]
    C --> D["Pointer Analysis (flow-insensitiv)"]
    D --> E["May-Lockset (flow-sensitiv)"]
    D --> F["Must-Lockset (flow-sensitiv)"]
    E --> G[Lock-Graph-Konstruktion]
    G --> H[Cycle Detection]
    F --> I[Non-Concurrency-Check]
    B -. "Graphsuche create/join" .-> I
    I -. "on demand pro Zyklus" .-> H
    H --> R{"Potenzieller Deadlock?"}
```

---

## 3. Programmkontrollfluss – das Fundament der Analyse

### 3.1 Warum ist der Kontrollfluss so wichtig?

- Die Frage „Welche Locks hält ein Thread **an dieser Stelle**?“ hängt davon ab, **über welchen Pfad** die Stelle erreicht wird.
- Der Kontrollfluss wird in der Pipeline **dreimal** benötigt:

| Wofür | Was wird aus dem Kontrollfluss gewonnen? |
|---|---|
| **Locksets** (May/Must) | Reihenfolge von `lock`/`unlock` entlang aller Pfade (flow-sensitiv) |
| **Kontext/Threads** (Places) | Über welche Aufrufe und `pthread_create` wurde eine Stelle erreicht? |
| **Non-Concurrency** | Liegt ein `pthread_join` auf **allen** Pfaden zwischen `create` und der Lock-Stelle? |

### 3.2 Von C zur ICFA

1. **Vorverarbeitung**
   - Function-Pointer-Aufrufe werden zu einer Fallunterscheidung `if (fp == f1) f1(); else if …`
   - Funktionen mit mehreren `return` werden auf **einen** Exit umgebaut
   - Ergebnis: ein **statischer**, vollständig bekannter Graph
2. **ICFA** (*Interprocedural Control Flow Automaton*)
   - Knoten = Programmpositionen, **Kanten = Operationen** (`lock(m)`, `x = 3`, `[a ≠ 0]`)
   - Zusätzliche Kanten zwischen Funktionen: `func_entry`, `func_exit`, `thread_entry`, `thread_exit`, `thread_join`
   - `lock`, `unlock`, `create`, `join` sind **primitive Operationen**; glibc wird nicht analysiert

<img src="images/ICFA_example.png" width="650"/>

*Abb.: ICFA aus dem Paper (Fig. 6). Gestrichelte Linien sind Funktions- und Thread-Übergänge.*









---

# Analyse von Beispiel 1 – Schritt für Schritt

Im Folgenden wird dieselbe Analyse-Pipeline auf das erste Beispiel angewendet. Die Darstellung ist bewusst vereinfacht und zeigt die für dieses Programm relevanten Informationen. Die genaue interne Ausgabe kann je nach Version des `rebased-deadlock-analysis`-Branches abweichen.

## 1. Vorverarbeitung und ICFA

CPROVER wandelt das C-Programm in eine **ICFA** (*Interprocedural Control Flow Automaton*) um. Knoten stehen für Programmpositionen (*Locations*), Kanten für Operationen und Kontrollflussübergänge. Zusätzlich werden Funktions- und Thread-Übergänge modelliert.

Für Beispiel 1 gibt es zwei relevante Kontrollflussbereiche:

- **Main-Thread:** Erzeugt `thread1`, sperrt danach `mutex2` und `mutex1`, gibt beide frei und führt anschließend `pthread_join` aus.
- **Thread 1:** Beginnt an der Thread-Einstiegsstelle, sperrt `mutex1` und `mutex2` und gibt beide in umgekehrter Reihenfolge frei.

```mermaid
flowchart LR
    subgraph MAIN[Main-Thread]
        M0["pthread_create(&tid, thread1)"] --> M1["lock(mutex2)"]
        M1 --> M2["lock(mutex1)"]
        M2 --> M3["unlock(mutex1)"]
        M3 --> M4["unlock(mutex2)"]
        M4 --> M5["pthread_join(tid)"]
        M5 --> M6["return"]
    end

    subgraph WORKER[Thread 1]
        T0["thread entry"] --> T1["lock(mutex1)"]
        T1 --> T2["lock(mutex2)"]
        T2 --> T3["unlock(mutex2)"]
        T3 --> T4["unlock(mutex1)"]
        T4 --> T5["thread exit"]
    end

    M0 -. "thread entry" .-> T0
    T5 -. "thread join" .-> M5
```

Die gestrichelten Kanten stehen für die modellierten Thread-Beziehungen: `pthread_create` führt zum Thread-Einstieg; der Thread-Abschluss ist mit der passenden Join-Stelle verbunden. Das Diagramm zeigt Kontrollfluss und Beziehungen, nicht einen festen zeitlichen Ablauf zwischen den Threads.

Das Analyseframework verwendet zusätzlich **Places**. Ein Place verbindet eine Programmposition mit dem Funktionsaufruf- und Thread-Erzeugungskontext, über den diese Position erreicht wurde. So kann dieselbe Funktion in unterschiedlichen Kontexten getrennt betrachtet werden.


## 2. Dependency Analysis

Die Dependency Analysis ermittelt zunächst, welche Anweisungen die für die Deadlock-Analyse relevanten Ausdrücke beeinflussen können. Relevant sind insbesondere:

- die Argumente der `pthread_mutex_lock`- und `pthread_mutex_unlock`-Aufrufe;
- die Thread-ID, die über `pthread_create` geschrieben und bei `pthread_join` verwendet wird.

**Im Beispiel:** Die Mutexes werden direkt über `&mutex1` und `&mutex2` adressiert. Es gibt keine zusätzlichen Pointer-Zuweisungen, deren Abhängigkeiten verfolgt werden müssten. Die Variable `tid` verbindet dagegen die Erzeugung des Threads mit dem späteren Join.

Die Dependency Analysis filtert damit potenziell relevante Zuweisungen und Funktionsübergänge für die nachfolgende Pointer-Analyse. Sie berechnet selbst noch nicht, auf welche Mutex-Objekte ein Pointer zeigt.


## 3. Pointer Analysis

Die Pointer-Analyse bestimmt für Pointer-Ausdrücke die Menge möglicher Speicherobjekte (*points-to set*). Sie ist im Paper flow-insensitive, arbeitet aber innerhalb des kontext- und thread-sensitiven Analyseframeworks.

**Im Beispiel:** Alle Lock-Aufrufe verwenden direkte Adressen globaler Mutex-Variablen. Daher sind die Zielmengen eindeutig:

| Ausdruck im Lock-Aufruf | Mögliches Zielobjekt |
|---|---|
| `&mutex1` | `{mutex1}` |
| `&mutex2` | `{mutex2}` |

Es gibt hier weder mehrere mögliche Ziele noch ein unbestimmtes Ziel `⋆`. Die Pointer-Analyse muss also keine mehrdeutigen Mutex-Referenzen berücksichtigen.


## 4. May Lockset Analysis

Die **May Lockset Analysis** berechnet, welche Locks an einer Programmposition möglicherweise bereits gehalten werden. Sie wird für die Lock-Graph-Konstruktion verwendet.

Für die Entstehung einer Graphkante ist die Menge **vor** dem jeweiligen `pthread_mutex_lock` entscheidend:

| Lock-Aufruf | Möglicherweise bereits gehalten (May Lockset) |
|---|---|
| Thread 1: `lock(mutex1)` | `{}` |
| Thread 1: `lock(mutex2)` | `{mutex1}` |
| Main: `lock(mutex2)` | `{}` |
| Main: `lock(mutex1)` | `{mutex2}` |

Beispiel: Wenn Thread 1 `mutex2` anfordert, kann er `mutex1` bereits halten. Deshalb kann daraus die Abhängigkeit `mutex1 → mutex2` entstehen.


## 5. Must Lockset Analysis

Die **Must Lockset Analysis** berechnet, welche Locks an einer Programmposition auf jedem relevanten Pfad sicher gehalten werden. Sie wird insbesondere von der Non-Concurrency Analysis verwendet, um gemeinsame Schutz-Locks zu erkennen.

In Beispiel 1 gibt es innerhalb der beiden Lock-Sequenzen keine Verzweigungen. Deshalb stimmen die relevanten May- und Must-Locksets an den Lock-Aufrufstellen überein:

| Lock-Aufruf | May Lockset | Must Lockset |
|---|---|---|
| Thread 1: `lock(mutex1)` | `{}` | `{}` |
| Thread 1: `lock(mutex2)` | `{mutex1}` | `{mutex1}` |
| Main: `lock(mutex2)` | `{}` | `{}` |
| Main: `lock(mutex1)` | `{mutex2}` | `{mutex2}` |

An den beiden für den Zyklus entscheidenden Stellen – Thread 1 fordert `mutex2` an und Main fordert `mutex1` an – gibt es **kein gemeinsames sicher gehaltenes Mutex**: `{mutex1} ∩ {mutex2} = {}`.


## 6. Lock-Graph-Konstruktion

Für jeden Lock-Aufruf kombiniert CPROVER:

1. die möglicherweise bereits gehaltenen Locks aus der May Lockset;
2. die möglichen Zielobjekte aus der Pointer-Analyse.

Für jedes Paar wird eine gerichtete Kante angelegt. Die ersten Lock-Aufrufe der beiden Threads erzeugen keine Kante, weil zuvor kein Mutex gehalten wird.

| Lock-Aufruf | Bereits gehalten | Angefordert | Graphkante |
|---|---|---|---|
| Thread 1: `lock(mutex2)` | `mutex1` | `mutex2` | `mutex1 → mutex2` |
| Main: `lock(mutex1)` | `mutex2` | `mutex1` | `mutex2 → mutex1` |

```text
mutex1 ──────▶ mutex2
   ▲              │
   └──────────────┘

Zyklus: mutex1 → mutex2 → mutex1
```

Im Paper enthält eine Kante zusätzlich den zugehörigen Place, damit die Lock-Abhängigkeit einem konkreten Programm- und Thread-Kontext zugeordnet werden kann.


## 7. Cycle Detection und Non-Concurrency Analysis

Die Cycle Detection findet den gerichteten Zyklus `mutex1 → mutex2 → mutex1`. Dieser ist zunächst ein **potenzieller** Deadlock.

Anschließend prüft die Non-Concurrency Analysis, ob die Lock-Operationen der Zyklus-Kanten nicht gleichzeitig ausgeführt werden können. Das Paper nennt dafür insbesondere zwei Kriterien:

- **Common Locks:** Die Must Locksets der beiden relevanten Stellen werden auf gemeinsame sicher gehaltene Mutexes geprüft. Hier ist der Schnitt leer: `{mutex1} ∩ {mutex2} = {}`. Der Zyklus kann also nicht durch ein gemeinsames Schutz-Lock ausgeschlossen werden.
- **Create/Join-Beziehungen:** Die Analyse berücksichtigt, ob eine Thread-Erzeugung und ein passender Join eine gleichzeitige Ausführung ausschließen. In Beispiel 1 liegt `pthread_join` erst hinter den beiden Lock-Aufrufen und den Unlocks im Main-Thread. Der Join verhindert daher nicht, dass die beiden entscheidenden Lock-Aufrufe gleichzeitig erreichbar sind.

**Ergebnis der Beispielanalyse:** Der Zyklus wird durch diese Non-Concurrency-Prüfung nicht ausgeschlossen und bleibt ein potenzieller Deadlock. Das passt zur oben gezeigten möglichen blockierenden Ausführung.


---


# Beispiel 2: False Negative - Join-vermittelter Deadlock – Grenze des Mutex-Lock-Graphs

**Kernaussage:** Ein Thread wartet in `pthread_join`, während der gejointe Thread auf ein Mutex wartet, das von einem weiteren Thread gehalten wird. Dieser weitere Thread wartet seinerseits auf ein Mutex des Main-Threads.

## Code

```c
#include <pthread.h>

pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_l1_l2(void *arg)
{
    pthread_mutex_lock(&l1);
    pthread_mutex_lock(&l2);

    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

static void *thread_l1(void *arg)
{
    pthread_mutex_lock(&l1);
    pthread_mutex_unlock(&l1);
    return NULL;
}

int main(void)
{
    pthread_t tid1, tid2;

    pthread_create(&tid1, NULL, thread_l1_l2, NULL);
    pthread_mutex_lock(&l2);
    pthread_create(&tid2, NULL, thread_l1, NULL);

    pthread_join(tid2, NULL);

    pthread_mutex_unlock(&l2);
    pthread_join(tid1, NULL);
    return 0;
}
```

## Eine mögliche Deadlock-Ausführung

```text
Zeit ↓

Main-Thread          Thread 1 (l1_l2)       Thread 2 (l1)
    |                       |                     |
    |                       |                     |
    |--- Create Thread 1 -->|                     |
    |                       |                     |
    |--- sperrt l2          |                     |
    |                       |                     |
    |                       |--- sperrt l1        |
    |                       |                     |
    |--- Create Thread 2 ------------------------>|
    |                       |                     |
    |                       |                     |--- fordert l1 an
    |                       |                     |    (wartet)
    |                       |                     |
    |--- pthread_join(tid2) |                     |
    |    (wartet)           |                     |
    |                       |                     |
    |                       |--- fordert l2 an   |
    |                       |    (wartet)         |
    |                       |                     |
    X                       X                     X
                DEADLOCK!
```

Die Wartekette lautet:

```text
Main wartet auf Thread 2 (pthread_join)
  └─ Thread 2 wartet auf l1
       └─ Thread 1 hält l1 und wartet auf l2
            └─ Main hält l2
```

## Sicht des Mutex-Lock-Graphs

- Thread 1 hält `l1`, während er `l2` anfordert: **`l1 → l2`**.
- Thread 2 fordert `l1` an, hält dabei aber kein anderes Mutex: **keine Lock-Graph-Kante**.
- Main hält `l2`, wartet aber mit `pthread_join` statt mit einem weiteren Mutex-Aufruf: **keine Lock-Graph-Kante**.

Es entsteht somit kein Mutex-Zyklus `l1 → l2 → l1`, obwohl die gezeigte Ausführung blockiert.

Ursache: Der Lockset wird immer nur lokal pro Thread erstellt und erkennt deshalb die verbindung nicht.

**Tool-Ausgabe:**
<img src="images/example_2_output.png" width="400"/>

---

# Beispiel 3: False Positive – ein Lock-Graph-Zyklus ohne realen Deadlock

**Kernaussage:** Die beiden Worker erzeugen die Lock-Reihenfolgen `l2 → l3` und `l3 → l2`. Der daraus entstehende Zyklus ist jedoch nicht ausführbar: `main` verwendet `l1` als Gate und ordnet damit die beiden Worker zeitlich.

## Code

```c
#include <pthread.h>
pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l3 = PTHREAD_MUTEX_INITIALIZER;


void* thread_l1_l2_l3(void*) {
  pthread_mutex_lock(&l1);
  pthread_mutex_lock(&l2);
  pthread_mutex_lock(&l3);
  pthread_mutex_unlock(&l3);
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l1);
return NULL;
}

void* thread_l3_l2(void*) {
  pthread_mutex_lock(&l3);
  pthread_mutex_lock(&l2);
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l3);
return NULL;
}

int main(void) {
  pthread_t tid1, tid2;

  pthread_create(&tid1, NULL, thread_l1_l2_l3, NULL);
  pthread_mutex_lock(&l1);
  pthread_create(&tid2, NULL, thread_l3_l2, NULL);

  pthread_join(tid2, NULL);

  pthread_mutex_unlock(&l1);
  
  pthread_join(tid1, NULL);
  return 0;
}
```

## Mögliche Ausführung:
```text
Zeit ↓

Main-Thread              Thread 1 (l1_l2_l3)       Thread 2 (l3_l2)
     |                            |                       |
     |                            |                       |
     |--- Create Thread 1 ------->|                       |
     |                            |                       |
     |--- sperrt l1               |                       |
     |                            |                       |
     |                            |--- fordert l1 an     |
     |                            |    (wartet)           |
     |                            |                       |
     |--- Create Thread 2 ------------------------------->|
     |                            |                       |
     |                            |                       |--- sperrt l3
     |                            |                       |
     |--- pthread_join(tid2)      |                       |
     |    (wartet)                |                       |
     |                            |                       |--- sperrt l2
     |                            |                       |
     |                            |                       |--- entsperrt l2
     |                            |                       |
     |                            |                       |--- entsperrt l3
     |                            |                       |
     |                            |                       |--- beendet sich
     |                            |                       |
     |<---------------------------------------------------|
     |    join beendet            |                       |
     |                            |                       |
     |--- entsperrt l1            |                       |
     |                            |                       |
     |                            |--- sperrt l1          |
     |                            |                       |
     |                            |--- sperrt l2          |
     |                            |                       |
     |                            |--- sperrt l3          |
     |                            |                       |
     |                            |--- entsperrt l3       |
     |                            |                       |
     |                            |--- entsperrt l2       |
     |                            |                       |
     |                            |--- entsperrt l1       |
     |<---------------------------|                       |
     |--- pthread_join(tid1)      |                       |
     |                            |                       |
     |--- beendet sich            |                       |
```

## Sicht des Lock Graphs

- `thread_l1_l2_l3`: Beim Anfordern von `l3` werden `l1` und `l2` gehalten. Daraus entstehen unter anderem `l2 → l3`.
- `thread_l3_l2`: Beim Anfordern von `l2` wird `l3` gehalten. Daraus entsteht `l3 → l2`.

```text
l2 ──────▶ l3
 ▲          │
 └──────────┘

Zyklus: l2 → l3 → l2
```

## Warum gibt es trotzdem keinen Deadlock?

`main` sperrt `l1`, bevor `tid2` erzeugt wird, und wartet auf `tid2`, bevor `l1` wieder freigegeben wird:

- **Worker 1 erhält `l1` zuerst:** `main` kann `l1` erst sperren, nachdem Worker 1 alle drei Locks wieder freigegeben hat. Worker 2 wird also erst danach gestartet.
- **`main` erhält `l1` zuerst:** Worker 1 bleibt an `l1` stehen. Worker 2 wird gestartet und durch `pthread_join(tid2, ...)` beendet, bevor `main` `l1` freigibt. Erst danach kann Worker 1 weiterlaufen.

Die beiden widersprüchlichen Lock-Reihenfolgen können somit nicht gleichzeitig wirksam werden. Der Zyklus im zusammengeführten Lock Graph ist in diesem Programm ein **False Positive**.

**Tool-Ausgabe:**
<img src="images/example_3_output.png" width="400"/>


# Fazit
- In der Projektarbeit wird von Soundfull gesprochen, obwohl es false Positives gibt.

---

## Quelle

Daniel Kroening, Daniel Poetzl, Peter Schrammel und Björn Wachter: **Sound Static Deadlock Analysis for C/Pthreads (Extended Version)**, arXiv:1607.06927, 2016.

---

# Setup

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
