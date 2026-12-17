# Statische Deadlock-Analyse mit CPROVER

**Grundlage:** Kroening, Poetzl, Schrammel, Wachter – ***Sound Static Deadlock Analysis for C/Pthreads*** (arXiv:1607.06927, 2016)

Verwendet wird der `rebased-deadlock-analysis`-Branch im [CBMC/CPROVER-Repository](https://github.com/diffblue/cbmc).

Das Tool arbeitet **statisch**: Es muss keine konkrete Thread-Ausführung stattfinden. Die Beispiele zeigen die Idee der Analyse; erwartete Ergebnisse sind nicht mit einer bereits ausgeführten Messung des Branches gleichzusetzen.

---

## 1. Motivation - Was ist ein Deadlock?

Ein **Deadlock** beschreibt einen Zustand, in dem mehrere Threads aufgrund gegenseitiger Abhängigkeiten von Ressourcen in einem unauflösbaren Wartezustand verharren, wodurch die Fortsetzung ihrer Ausführung verhindert wird.

- **Warum statisch?**
  - Ein Deadlock tritt nur bei einem bestimmten Thread-Schedule auf.
  - Auch 100 % Zeilenabdeckung im Test findet ihn nicht zuverlässig.
  - Eine statische Analyse betrachtet **alle** Schedules auf einmal, ohne das Programm auszuführen.


## 2. Beispiel 1: Vertauschte Lock-Reihenfolge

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

    pthread_mutex_lock(&mutex2);        // hält: {}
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

**Idee der Analyse: der Lock-Graph**

```text
mutex1 ──────▶ mutex2
   ▲              │
   └──────────────┘

Zyklus -> Deadlock-Kandidat
```

- Knoten = Lock-Objekte
- Kante `a → b` bedeutet: Ein Thread **fordert `b` an, während er `a` (möglicherweise) hält**
- **Zyklus** im Graphen → potenzieller Deadlock


**Tool-Ausgabe:**

```bash
goto-cc example_1.c -o example_1.o
goto-instrument example_1.o --show-deadlocks
```

<img src="images/example_1_output.png" width="400"/>

---

# 3. Aufbau des Analyse-Tools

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

## 4. Die Phasen im Einzelnen – Kontrollfluss als Fundament

### 4.1 Warum ist der Kontrollfluss so wichtig?

- Die Frage „Welche Locks hält ein Thread **an dieser Stelle**?“ hängt davon ab, **über welchen Pfad** die Stelle erreicht wird.
- Der Kontrollfluss wird in der Pipeline **dreimal** benötigt:

| Wofür | Was wird aus dem Kontrollfluss gewonnen? |
|---|---|
| **Locksets** (May/Must) | Reihenfolge von `lock`/`unlock` entlang aller Pfade (flow-sensitiv) |
| **Kontext/Threads** (Places) | Über welche Aufrufe und `pthread_create` wurde eine Stelle erreicht? |
| **Non-Concurrency** | Liegt ein `pthread_join` auf **allen** Pfaden zwischen `create` und der Lock-Stelle? |

### 4.2 Von C zur ICFA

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



### 4.3 Dependency Analysis – irrelevanten Code wegfiltern

- **Ziel:** die teure Pointer-Analyse nur auf Code anwenden, der für Locks überhaupt eine Rolle spielt

<details>
<summary><b>Beispiel</b></summary>

- **Startausdrücke:** Argumente von `lock`/`unlock` sowie die Thread-ID bei `create`/`join`
- **Prinzip:** Zwei Anweisungen hängen zusammen, wenn sie einen **gemeinsamen Variablennamen** haben. Das wird transitiv fortgesetzt, bis sich nichts mehr ändert (Fixpunkt).
- **Funktionen:** Eine Funktion ohne relevante Zuweisung, auch nicht in ihren Aufrufen, wird für die Pointer-Analyse komplett übersprungen
- Die Analyse ist flow- und kontext-insensitiv und arbeitet nur auf Namen. Sie ist dadurch **billig und überapproximierend**, also sound.

```c
pthread_mutex_t a;
pthread_mutex_t *p, *q;
int x;

void log_stats(void) { x++; }   // ✘ keine relevante Variable → Aufruf wird übersprungen

void *worker(void *arg) {
    q = &a;                     // ✔ teilt q mit "p = q"  (Runde 2)
    p = q;                      // ✔ teilt p mit lock(p)  (Runde 1)
    x = 3;                      // ✘ kein gemeinsamer Name
    log_stats();                // ✘
    pthread_mutex_lock(p);      // Startausdruck: {p}
    pthread_mutex_unlock(p);
    return NULL;
}
```

```text
Relevante Namen:  {p}  →  {p, q}  →  {p, q, a}  → stabil
```
</details>

### 4.4 Pointer-Analyse – worauf zeigt ein Lock-Ausdruck?

- **Ergebnis:** Für jeden Lock-Ausdruck `a` an jeder Programmstelle `p` die Menge `vs(p, a)` der Mutex-Objekte, auf die `a` zeigen kann
  - `vs` = *value set*, `p` = Programmstelle (Place), `a` = Lock-Ausdruck
  - eine endliche Menge von Objekten, z. B. `{m1, m2}`
  - oder `⋆` („unbestimmt“, kann auf jedes Lock zeigen)
- **Flow-insensitiv:** Die Reihenfolge der Anweisungen wird ignoriert, alle Zuweisungen gelten überall
  - Das ist **sound auch bei Nebenläufigkeit**, weil ein anderer Thread einen Pointer jederzeit ändern kann
- **Kontext- und thread-sensitiv** über Places (siehe 4.6): Lock-Wrapper werden pro Aufrufstelle getrennt betrachtet

<details>
<summary><b>Beispiel</b></summary>

```c
pthread_mutex_t *ptr;

ptr = &m1;
pthread_mutex_lock(ptr);    // flow-insensitiv: vs(p, ptr) = {m1, m2}
pthread_mutex_unlock(ptr);
ptr = &m2;
pthread_mutex_lock(ptr);    // flow-insensitiv: vs(p, ptr) = {m1, m2}

pthread_mutex_lock(&list->node->mtx);   // Heap-Struktur → kann zu vs = ⋆ werden
```

| Lock-Ausdruck | Points-to | Folge für den Lock-Graph |
|---|---|---|
| `&mutex1` | `{mutex1}` | präzise, genau eine Kante |
| `ptr` (zwei Zuweisungen) | `{m1, m2}` | Kanten zu **beiden** Locks |
| `&list->node->mtx` | ggf. `⋆` | Kanten zu **allen** Locks → viele Zyklen |

</details>

### 4.5 May- und Must-Lockset: Merge-Punkte entscheiden

```c
if (c)
    pthread_mutex_lock(&a);
pthread_mutex_lock(&b);      // May = {a}   Must = {}
```

```mermaid
flowchart TD
    S["Start: {}"] -->|"[c]"| L["lock(a) → {a}"]
    S -->|"[!c]"| M
    L --> M(("Merge"))
    M --> B["lock(b)<br/>May = {a} ∪ {} = {a}<br/>Must = {a} ∩ {} = {}"]
```

- `lock(a)` fügt die Points-to-Menge `vs(p, a)` zum Lockset hinzu, `unlock(a)` entfernt sie wieder
- **May-Lockset** (Vereinigung ∪): „kann gehalten sein“ → für **Lock-Graph-Kanten** (keine Kante darf fehlen)
- **Must-Lockset** (Schnitt ∩): „wird sicher gehalten“ → zum **Verwerfen** von Zyklen (nur bei Sicherheit verwerfen)
- Schleifen: Die Fixpunkt-Iteration (Worklist) terminiert, weil der Verband endlich und die Transferfunktion monoton ist.
- **Lock-Graph:** Für jedes `lock` an Place `p` entsteht eine Kante von jedem Lock aus dem May-Lockset zu jedem Lock aus `vs(p, a)`.

### 4.6 Places: Kontext- und Thread-Sensitivität

- **Place** = Tupel aus Aufruf- und Create-Stellen und der aktuellen Position, z. B. `(create@main, lock(mutex2)@thread1)`
- Dieselbe Funktion wird **pro Aufrufkontext getrennt** analysiert. Das ist wichtig bei Lock-Wrappern wie `vlc_mutex_lock(p)`.
- Aus dem Place ergibt sich der **abstrakte Thread**: das Präfix bis zur letzten `create`-Stelle
- `thread_entry` setzt das Lockset auf `{}`: **Jeder Thread startet ohne Locks.**


### 4.7 Non-Concurrency-Check (Create/Join + Common Locks)

- Frage: „Kann Stelle *p₁* (Thread 1) gleichzeitig mit Stelle *p₂* (Main) laufen?“
- **Common Locks:** Ist `Must(p₁) ∩ Must(p₂) ≠ {}`, schützt ein gemeinsames Lock beide Stellen → nicht nebenläufig
- **Create/Join** über eine Graphsuche auf der ICFA:
  - `has_path(create, p₂)`: Gibt es einen Weg vom `create` zur Lock-Stelle?
  - `on_all_paths(create, join, p₂)`: Liegt der passende `join` auf **allen** Wegen dorthin? (Dominatoren)

<details>
<summary><b>Beispiel</b></summary>

```mermaid
flowchart LR
    C["create(tid)"] --> L2["lock(mutex2)"] --> L1["lock(mutex1)"] --> U["unlock …"] --> J["join(tid)"]
    style J fill:#f8d7da
    style L1 fill:#fff3cd
```

- In Beispiel 1 liegt `join` **hinter** den Locks → kein Ausschluss → Zyklus bleibt bestehen
- Wenn `join` **vor** den Locks steht, dominiert er die Lock-Stelle → Zyklus wird verworfen

</details>

---

## 5. Beispiel 1 komplett durch die Pipeline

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

    pthread_mutex_lock(&mutex2);        // hält: {}
    pthread_mutex_lock(&mutex1);        // hält{mutex2} => Kante mutex2 -> mutex1
    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);
    
    pthread_join(tid, NULL);
    return 0;
}
```



#### Ablauf:

| Phase | Ergebnis für Beispiel 1 |
|---|---|
| ICFA | 2 Threads: `main` und `thread1` (über `thread_entry` an `create`) |
| Dependency | relevant: `&mutex1`, `&mutex2`, `tid` (für `create` und `join`) |
| Pointer | trivial, jeder Lock-Ausdruck zeigt auf genau ein Mutex |

**Locksets und Kanten:**

| Lock-Aufruf | Place (Thread) | Points-to | May | Must | Kante |
|---|---|---|---|---|---|
| T1: `lock(mutex1)` | `(create, ·)` → T1 | `{mutex1}` | `{}` | `{}` | – |
| T1: `lock(mutex2)` | `(create, ·)` → T1 | `{mutex2}` | `{mutex1}` | `{mutex1}` | `mutex1 → mutex2` |
| Main: `lock(mutex2)` | `(·)` → Main | `{mutex2}` | `{}` | `{}` | – |
| Main: `lock(mutex1)` | `(·)` → Main | `{mutex1}` | `{mutex2}` | `{mutex2}` | `mutex2 → mutex1` |

**Zyklus prüfen** (`mutex1 → mutex2 → mutex1`):

- Common Locks: `Must(T1) ∩ Must(Main) = {mutex1} ∩ {mutex2} = {}` → kein gemeinsames Schutz-Lock
- Create/Join: `join(tid)` liegt nicht auf dem Pfad `create → lock(mutex1)` → die Stellen sind nebenläufig
- ⇒ **potenzieller Deadlock** ✔ (echter Deadlock)

**Tool-Ausgabe:**

```bash
goto-cc example_1.c -o example_1.o
goto-instrument example_1.o --show-deadlocks
```

<img src="images/example_1_output.png" width="380"/>

- `Number of cycles: 1` → ein Zyklus im Lock-Graph
- `Number of non-concurrency checks: 1` → dieser Zyklus wurde geprüft
- `potential deadlocks 1` → er wurde **nicht** verworfen



---

## 6. Soundness: Was die Analyse garantiert und was nicht

| Begriff | Bedeutung | Konsequenz |
|---|---|---|
| **Sound** | Jeder echte Deadlock wird gemeldet | **Keine False Negatives** |
| **Complete / präzise** | Jede Meldung ist ein echter Deadlock | **Keine False Positives** |

- Beides zugleich ist unmöglich, denn Deadlock-Freiheit ist unentscheidbar (Satz von Rice).
- Das Paper entscheidet sich für **sound**: Es überapproximiert, und deshalb sind **False Positives zu erwarten**.
- **Soundness gilt nur relativ zum Modell:**
  - Programme ohne Undefined Behaviour
  - Deadlock = Zyklus aus **Mutexes** (Lock Allocation Graph aus Threads und Locks)
  - Vorausgesetzt wird, dass Pointer- und Non-Concurrency-Analyse korrekt sind


---


## 7. Beispiel 2: False Negative - Join-vermittelter Deadlock

<details>
<summary></summary>

**Kernaussage:** Main wartet per `pthread_join` und hält dabei ein Mutex. Diese Wartebeziehung kennt der Lock-Graph nicht.

```c
#include <pthread.h>

pthread_mutex_t m1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t m2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_m1_m2(void *arg)
{
    pthread_mutex_lock(&m1);
    pthread_mutex_lock(&m2);

    pthread_mutex_unlock(&m2);
    pthread_mutex_unlock(&m1);
    return NULL;
}

static void *thread_m1(void *arg)
{
    pthread_mutex_lock(&m1);
    pthread_mutex_unlock(&m1);
    return NULL;
}

int main(void)
{
    pthread_t tid1, tid2;

    pthread_create(&tid1, NULL, thread_m1_m2, NULL);
    pthread_mutex_lock(&m2);
    pthread_create(&tid2, NULL, thread_m1, NULL);

    pthread_join(tid2, NULL);

    pthread_mutex_unlock(&m2);
    pthread_join(tid1, NULL);
    return 0;
}
```

#### Deadlock-Ausführung

```text
Main-Thread          Thread 1 (m1_m2)       Thread 2 (m1)
    |                       |                     |
    |--- Create Thread 1 -->|                     |
    |--- lock(m2)           |                     |
    |                       |--- lock(m1)         |
    |--- Create Thread 2 ------------------------>|
    |                       |                     |--- fordert m1 an
    |                       |                     |    (wartet)
    |--- pthread_join(tid2) |                     |
    |    (wartet)           |                     |
    |                       |--- fordert m2 an    |
    |                       |    (wartet)         |
    |                       |                     |
    X                       X                     X
                        DEADLOCK
```

**Die Wartekette lautet:**

```text
Main wartet auf Thread 2 (pthread_join)
  └─ Thread 2 wartet auf m1
       └─ Thread 1 hält m1 und wartet auf m2
            └─ Main hält m2
```


| Wartebeziehung | Im Lock-Graph? | Warum? |
|---|---|---|
| Thread 1: hält `m1`, will `m2` | ✔ `m1 → m2` | normale Lock-Kante |
| Thread 2: will `m1` | ✘ | sein Lockset ist `{}` (Thread startet leer) |
| Main: hält `m2`, wartet auf **Thread** | ✘ | `join` ist keine Lock-Operation |

**Tool-Ausgabe:**

<img src="images/example_2_output.png" width="400"/>

- `Number of cycles: 0` → **kein Kandidat, keine Meldung**, obwohl ein Deadlock existiert

- **Kein Widerspruch zur Soundness:** Das Paper garantiert nur, dass Zyklen gefunden werden, in denen **jedes** Glied das Warten auf einen **Mutex** ist.
  - Hier wartet Main per `join` auf **Thread 2** und nicht auf einen Mutex. Der Zyklus fällt damit nicht unter diese Definition und liegt **außerhalb des Modells**.

</details>

---

## 8. Beispiel 3: False Positive – ein Lock-Graph-Zyklus ohne realen Deadlock

<details>
<summary></summary>

**Kernaussage:** Der Lock-Graph enthält einen Zyklus, aber `main` verhindert mit `m1` als Schutzlock, dass die beiden Worker gleichzeitig in ihren kritischen Abschnitten sind.

```c
#include <pthread.h>
pthread_mutex_t m1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t m2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t m3 = PTHREAD_MUTEX_INITIALIZER;


void* thread_m1_m2_m3(void*) {
  pthread_mutex_lock(&m1);
  pthread_mutex_lock(&m2);
  pthread_mutex_lock(&m3);
  pthread_mutex_unlock(&m3);
  pthread_mutex_unlock(&m2);
  pthread_mutex_unlock(&m1);
return NULL;
}

void* thread_m3_m2(void*) {
  pthread_mutex_lock(&m3);
  pthread_mutex_lock(&m2);
  pthread_mutex_unlock(&m2);
  pthread_mutex_unlock(&m3);
return NULL;
}

int main(void) {
  pthread_t tid1, tid2;

  pthread_create(&tid1, NULL, thread_m1_m2_m3, NULL);
  pthread_mutex_lock(&m1);
  pthread_create(&tid2, NULL, thread_m3_m2, NULL);

  pthread_join(tid2, NULL);

  pthread_mutex_unlock(&m1);
  
  pthread_join(tid1, NULL);
  return 0;
}
```

#### Mögliche Ausführung:
```text
Main-Thread              Thread 1 (m1_m2_m3)       Thread 2 (m3_m2)
     |                            |                       |
     |--- Create Thread 1 ------->|                       |
     |--- lock(m1)                |                       |
     |                            |--- fordert m1 an      |
     |                            |    (wartet)           |
     |--- Create Thread 2 ------------------------------->|
     |                            |                       |--- lock(m3)
     |--- pthread_join(tid2)      |                       |
     |    (wartet)                |                       |
     |                            |                       |--- lock(m2)
     |                            |                       |--- unlock(m2)
     |                            |                       |--- unlock(m3)
     |<---------------------------------------------------|
     |    join beendet            |                       |
     |--- unlock(m1)              |                       |
     |                            |                       |
     |                            |--- lock(m1)           |
     |                            |--- lock(m2)           |
     |                            |--- lock(m3)           |
     |                            |--- unlock(m3)         |
     |                            |--- unlock(m2)         |
     |                            |--- unlock(m1)         |
     |<---------------------------|                       |
     |--- pthread_join(tid1)      |                       |
     |--- beendet sich            |                       |
```

**Warum kein echter Deadlock?** Thread 2 existiert nur, solange `main` `m1` hält:

- Hat Thread 1 `m1` zuerst bekommen, dann kann `main` `m1` erst sperren, wenn Thread 1 fertig ist. Thread 2 startet also danach.
- Hat `main` `m1` zuerst bekommen, dann blockiert Thread 1 an `m1`. Thread 2 läuft vollständig durch und wird gejoint. Erst danach gibt `main` `m1` frei.

**Warum meldet die Analyse trotzdem einen Deadlock?** Beide Prüfungen des Non-Concurrency-Checks versagen:

| Kriterium | Ergebnis | Grund |
|---|---|---|
| Common Locks | `Must(T1) ∩ Must(T2) = {m1,m2} ∩ {m3} = {}` ✘ | `m1` hält **main**, nicht Thread 2. Thread 2 startet mit leerem Lockset |
| Create/Join | Thread 1 wird erst **nach** `create(tid2)` gejoint ✘ | Die Ordnung entsteht durch das **Mutex** und nicht durch den Kontrollfluss |

**Tool-Ausgabe:**

<img src="images/example_3_output.png" width="400"/>

- `cycles: 1`, `non-concurrency checks: 1`, `potential deadlocks 1` → **False Positive**

</details>


## 9. Fazit

- **Kernidee:** Deadlock-Suche wird zur **Zyklensuche im Lock-Graphen**. Da Locksets thread-lokal sind, müssen keine Interleavings aufgezählt werden. Dadurch skaliert die Analyse.
- **Ergebnis im Paper:** Von 715 Debian-Programmen wurden 262 als deadlockfrei bewiesen, und alle 8 eingebauten Deadlocks wurden gefunden. Rund die Hälfte der Programme lief jedoch in Timeout oder Out-of-Memory.
- **Grenzen:** „Sound“ gilt nur für Mutex-Zyklen, Wartebeziehungen über `join` fehlen (FN, Bsp. 2). Schutz durch ein Lock, das ein *anderer* Thread hält, wird nicht erkannt (FP, Bsp. 3). Die Pointer-Analyse ist Flaschenhals und Hauptquelle von FPs.

---

## Anhang

### Quelle

Daniel Kroening, Daniel Poetzl, Peter Schrammel und Björn Wachter: **Sound Static Deadlock Analysis for C/Pthreads (Extended Version)**, arXiv:1607.06927, 2016.

---

### Setup

Die vollständige Setup-Anleitung (WSL Ubuntu 22.04, Build-Fixes für Bison 3.8) steht in der [SETUP.md](SETUP.md).