# Statische Deadlock-Analyse mit CPROVER

**Seminarvortrag (10 min)** · Grundlage: Kroening, Poetzl, Schrammel, Wachter – *Sound Static Deadlock Analysis for C/Pthreads* (arXiv:1607.06927, 2016)

- Tool: `goto-instrument --show-deadlocks` aus dem Branch [`rebased-deadlock-analysis`](https://github.com/diffblue/cbmc/tree/rebased-deadlock-analysis) des CBMC/CPROVER-Repositorys
- Alle Tool-Ausgaben in dieser README wurden mit diesem Branch erzeugt (Screenshots in `images/`)
- Vertiefungen:
  - [Kontrollfluss & ICFA im Detail](docs/Kontrollfluss_ICFA.md)
  - [False Positives & False Negatives im Detail](docs/False_Positives_und_Negatives.md)
  - [Demo-Varianten zum Ausprobieren](demo_varianten/)
  - Ausführliche Schritt-für-Schritt-Analyse von Beispiel 1: [README.md](README.md)

> **Hinweis zur Präsentation:** Die aufklappbaren Blöcke „🎤 Sprechtext“ sind nur für mich als Vortragenden. Sie bleiben beim Zeigen zugeklappt.

---

## Ablauf (10 Minuten)

| Zeit | Abschnitt | Kernbotschaft |
|---|---|---|
| 0:00 – 0:45 | [1. Motivation & Deadlock](#1-motivation--was-ist-ein-deadlock) | Deadlocks sind schwer zu testen, deshalb statisch analysieren |
| 0:45 – 1:45 | [2. Beispiel 1 & Lock-Graph-Idee](#2-beispiel-1-vertauschte-lock-reihenfolge) | Zyklus im Lock-Graph = Deadlock-Kandidat |
| 1:45 – 2:30 | [3. Aufbau des Tools](#3-aufbau-des-tools--überblick) | Pipeline: Kandidaten finden, Kandidaten verwerfen |
| 2:30 – 5:30 | [4. Die Phasen im Einzelnen](#4-die-phasen-im-einzelnen--kontrollfluss-als-fundament) | **Schwerpunkt:** Kontrollfluss, Dependency, Pointer, Locksets, Non-Concurrency |
| 5:30 – 6:15 | [5. Beispiel 1 durch die Pipeline](#5-beispiel-1-komplett-durch-die-pipeline) | Vom Programm zum Befund, Tool-Ausgabe |
| 6:15 – 6:45 | [6. Was heißt „sound“?](#6-was-heißt-sound) | Sound bedeutet: keine False Negatives |
| 6:45 – 7:30 | [7. Beispiel 2: False Negative](#7-beispiel-2-false-negative--join-vermittelter-deadlock) | Warten auf `join` steht nicht im Modell |
| 7:30 – 8:45 | [8. Beispiel 3: False Positive](#8-beispiel-3-false-positive--gate-lock-in-einem-anderen-thread) | Schutz durch das Lock eines anderen Threads wird nicht erkannt |
| 8:45 – 10:00 | [9. Fazit](#9-fazit) | Thread-lokale Sicht: daher Skalierbarkeit, daher FP/FN |

---

## 1. Motivation – Was ist ein Deadlock?

- **Deadlock:** Eine Menge von Threads wartet zyklisch aufeinander. Keiner kann fortfahren.
- Coffman-Bedingungen: Mutual Exclusion · Hold-and-Wait · No Preemption · **Circular Wait**
  - Bei Mutexes gelten die ersten drei immer. Die Analyse sucht deshalb gezielt nach **Circular Wait**.
- **Warum statisch?**
  - Ein Deadlock tritt nur bei einem bestimmten Thread-Schedule auf.
  - Auch 100 % Zeilenabdeckung im Test findet ihn nicht zuverlässig.
  - Eine statische Analyse betrachtet **alle** Schedules auf einmal, ohne das Programm auszuführen.

<details>
<summary>🎤 Sprechtext</summary>

- Ein reales Beispiel aus dem Paper: der Northeastern Blackout 2003. Ein Überwachungssystem fror ein, und ein lokales Stromproblem wurde nicht gemeldet.
- Ein Deadlock ist ein Heisenbug: Unter dem Debugger oder mit zusätzlichen Log-Ausgaben ändert sich das Timing, und der Fehler verschwindet.
- Dynamische Tools wie Helgrind sehen nur die Ausführungen, die tatsächlich stattfinden.
- Das Paper möchte für Programme **beweisen**, dass sie deadlockfrei sind. Das gelingt nur statisch.

</details>

---

## 2. Beispiel 1: Vertauschte Lock-Reihenfolge

**Kernaussage:** Zwei Threads sperren dieselben Mutexes in umgekehrter Reihenfolge.

```c
pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread1(void *arg) {
    pthread_mutex_lock(&mutex1);      // hält: {}
    pthread_mutex_lock(&mutex2);      // hält: {mutex1}  → Kante mutex1 → mutex2
    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);
    return NULL;
}

int main(void) {
    pthread_t tid;
    pthread_create(&tid, NULL, thread1, NULL);
    pthread_mutex_lock(&mutex2);      // hält: {}
    pthread_mutex_lock(&mutex1);      // hält: {mutex2}  → Kante mutex2 → mutex1
    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);
    pthread_join(tid, NULL);
    return 0;
}
```

**Deadlock-Schedule:**

```text
Main                         Thread 1
 |-- create(thread1) ------->|
 |-- lock(mutex2) ✓          |
 |                           |-- lock(mutex1) ✓
 |-- lock(mutex1) ⏳         |
 |                           |-- lock(mutex2) ⏳
 X          DEADLOCK         X
```

**Idee der Analyse: der Lock-Graph**

- Knoten = Lock-Objekte
- Kante `a → b` bedeutet: Ein Thread **fordert `b` an, während er `a` (möglicherweise) hält**
- **Zyklus** im Graphen → potenzieller Deadlock

```text
mutex1 ──▶ mutex2
   ▲          │
   └──────────┘      Zyklus → Deadlock-Kandidat
```

<details>
<summary>🎤 Sprechtext</summary>

- Jeder Lock-Aufruf liefert die Frage: „Was halte ich gerade, und was will ich jetzt haben?“ Daraus entstehen die Kanten.
- Der Graph fasst alle Threads zusammen. Ein Zyklus bedeutet, dass es zwei Stellen mit widersprüchlicher Lock-Reihenfolge gibt.
- **Wichtig:** Ein Zyklus ist erst ein **Kandidat**. Ob die beiden Stellen wirklich gleichzeitig ausgeführt werden können, prüft die Analyse später (Non-Concurrency).
- Überleitung: Die Kanten benötigen die Information „was halte ich an dieser Stelle?“. Diese Information hängt vom **Kontrollfluss** ab. Zuerst ein kurzer Überblick, wie das Tool aufgebaut ist.

</details>

---

## 3. Aufbau des Tools – Überblick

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

| Phase | Aufgabe in einem Satz |
|---|---|
| **Vorverarbeitung + ICFA** | C-Programm wird zu einem Kontrollflussgraphen über alle Funktionen und Threads |
| **Dependency Analysis** | Welche Zuweisungen können die Lock-Ausdrücke beeinflussen? Alle anderen werden weggefiltert |
| **Pointer Analysis** | Auf welche Mutex-Objekte kann ein Lock-Ausdruck zeigen? |
| **May-/Must-Lockset** | Welche Locks sind an jeder Stelle *möglicherweise* / *sicher* gehalten? |
| **Lock-Graph + Cycle Detection** | Kanten „gehalten → angefordert“, dann Zyklen suchen |
| **Non-Concurrency-Check** | Kann ein Zyklus wirklich gleichzeitig ablaufen? Wenn nicht, wird er verworfen |

- **Rechter Strang (May → Lock-Graph):** Deadlock-Kandidaten **finden**
- **Linker Strang (Must → Non-Concurrency):** unmögliche Kandidaten **verwerfen**
- **Alles** außer der Cycle Detection läuft auf der ICFA, also auf dem **Kontrollfluss**

<details>
<summary>🎤 Sprechtext</summary>

- Das Tool ist keine einzelne Analyse, sondern eine **Pipeline**. Jede Phase nutzt die Ergebnisse der vorherigen.
- Die Pipeline lässt sich in zwei Hälften lesen: Die eine sammelt großzügig Kandidaten, damit nichts übersehen wird (Soundness). Die andere sortiert vorsichtig wieder aus, damit nicht zu viele Fehlalarme übrig bleiben (Präzision).
- Der gestrichelte Pfeil bedeutet „on demand“: Die Non-Concurrency wird nur für Zyklen berechnet, die tatsächlich gefunden wurden. Das spart Zeit.
- Überleitung: Ich gehe die Phasen jetzt der Reihe nach durch und beginne mit dem Fundament, dem Kontrollfluss.

</details>

---

## 4. Die Phasen im Einzelnen – Kontrollfluss als Fundament

> Ausführliche Erklärung mit Formeln, Algorithmen und Varianten: **[docs/Kontrollfluss_ICFA.md](docs/Kontrollfluss_ICFA.md)**

### 4.1 Warum ist der Kontrollfluss so wichtig?

- Die Frage „Welche Locks hält ein Thread **an dieser Stelle**?“ hängt davon ab, **über welchen Pfad** die Stelle erreicht wird.
- Der Kontrollfluss wird in der Pipeline **dreimal** benötigt:

| Wofür | Was wird aus dem Kontrollfluss gewonnen? |
|---|---|
| **Locksets** (May/Must) | Reihenfolge von `lock`/`unlock` entlang aller Pfade (flow-sensitiv) |
| **Kontext/Threads** (Places) | Über welche Aufrufe und `pthread_create` wurde eine Stelle erreicht? |
| **Non-Concurrency** | Liegt ein `pthread_join` auf **allen** Pfaden zwischen `create` und der Lock-Stelle? |

<details>
<summary>🎤 Sprechtext</summary>

- **Warum ist das der Kern?** Jede der späteren Analysen ist eine Datenflussanalyse **über** diesem Graphen. Wenn der Graph falsch ist, ist alles danach falsch.

</details>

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

<details>
<summary>🎤 Sprechtext</summary>

- **CFA statt CFG:** Im Paper liegen die Operationen auf den **Kanten** und nicht in den Knoten. Eine Transferfunktion gehört damit genau zu einer Kante, und das passt direkt zur abstrakten Interpretation.
- **Function-Pointer-Removal:** Ohne diesen Schritt wäre unbekannt, wohin ein Aufruf springt, und der Graph wäre unvollständig. Als Ziele kommen nur typkompatible Funktionen in Frage, deren Adresse irgendwo genommen wird. Das ist sound und trotzdem klein.

</details>

### 4.3 Dependency Analysis – irrelevanten Code wegfiltern

- **Ziel:** die teure Pointer-Analyse nur auf Code anwenden, der für Locks überhaupt eine Rolle spielt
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

<details>
<summary>🎤 Sprechtext</summary>

- Die Pointer-Analyse ist der teuerste Schritt. Die Dependency Analysis ist ein **billiger Vorfilter**, der ihr Arbeit abnimmt.
- Gearbeitet wird nur mit Variablennamen und nicht mit Speicheradressen. Sonst bräuchte man bereits eine Pointer-Analyse, also genau das, was man beschleunigen will.
- **Warum ist das sound?** Damit zwei Ausdrücke auf denselben Speicher zugreifen können, muss die Adresse über eine Kette von Zuweisungen weitergereicht worden sein, z. B. `q = &x; p = q;`. Benachbarte Glieder dieser Kette teilen immer einen Namen. Über gemeinsame Namen findet man also jede mögliche Abhängigkeit, eventuell auch ein paar zu viel.
- Bedingungen wie `if (...)` werden bewusst ignoriert, denn die Pointer-Analyse ist ohnehin flow-insensitiv.
- **Zahlen aus dem Paper:** Im Mittel bleiben nur 40 % der Zuweisungen und 63 % der Funktionen relevant. Die Pointer-Analyse wird dadurch im Schnitt um 60 % schneller und braucht 27 % weniger Speicher.
- In unseren Beispielen ist der Effekt klein: Dort steht direkt `&mutex1`. Relevant ist nur die Thread-ID `tid`, weil sie `create` und `join` verbindet.

</details>

### 4.4 Pointer-Analyse – worauf zeigt ein Lock-Ausdruck?

- **Ergebnis:** Für jeden Lock-Ausdruck `a` an jeder Programmstelle `p` die Menge `vs(p, a)` der Mutex-Objekte, auf die `a` zeigen kann
  - `vs` = *value set*, `p` = Programmstelle (Place), `a` = Lock-Ausdruck
  - eine endliche Menge von Objekten, z. B. `{m1, m2}`
  - oder `⋆` („unbestimmt“, kann auf jedes Lock zeigen)
- **Flow-insensitiv:** Die Reihenfolge der Anweisungen wird ignoriert, alle Zuweisungen gelten überall
  - Das ist **sound auch bei Nebenläufigkeit**, weil ein anderer Thread einen Pointer jederzeit ändern kann
- **Kontext- und thread-sensitiv** über Places (siehe 4.6): Lock-Wrapper werden pro Aufrufstelle getrennt betrachtet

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

<details>
<summary>🎤 Sprechtext</summary>

- Der Lock-Graph spricht über **Lock-Objekte**, im Code stehen aber **Ausdrücke**. Die Pointer-Analyse übersetzt das eine in das andere.
- **Warum flow-insensitiv?** Eine flow-sensitive Pointer-Analyse müsste bei mehreren Threads alle Interleavings berücksichtigen, weil ein anderer Thread `ptr` zwischendurch umbiegen kann. Flow-insensitiv heißt „jede Zuweisung kann jederzeit gewirkt haben“. Das deckt alle Interleavings automatisch ab.
- Der Preis ist Präzision: Im Beispiel zeigt `ptr` scheinbar immer auf beide Mutexes. Daraus kann ein **Fehlalarm** entstehen → [Demo 4](demo_varianten/example_4_pointer_fp.c) mit 91 Zyklen.
- **Zahlen aus dem Paper:** Die Pointer-Analyse braucht **93 % der Gesamtlaufzeit** und ist die **Hauptursache für Fehlalarme**, vor allem bei Locks in dynamischen Datenstrukturen (`⋆`).
- Implementierungsdetail: Im Branch ist die Pointer-Analyse per Default flow-sensitiv. Die Variante aus dem Paper wird mit `--flow-insensitive-value-set-analysis` aktiviert.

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

<details>
<summary>🎤 Sprechtext</summary>

- **May und Must am Merge-Punkt:** Das ist die zentrale Designentscheidung. Für das **Finden** von Kanten nehmen wir die großzügige Variante, damit nichts übersehen wird. Für das **Verwerfen** nehmen wir die strenge Variante, damit nichts fälschlich verworfen wird. Beide Richtungen sind sound.
  - Das Paper nennt das Tool Jade, das an dieser Stelle May statt Must verwendet und dadurch unsound wird.
- **Warum funktioniert flow-sensitiv ohne Interleavings?** Das Lockset eines Threads ändert **nur dieser Thread selbst**. Darum genügt es, jeden Thread einzeln entlang seines Kontrollflusses zu analysieren, ohne alle Verschränkungen aufzuzählen. Das macht die Analyse skalierbar.
- Im Gegensatz dazu ist die Pointer-Analyse flow-**in**sensitiv: Pointer können **andere** Threads ändern, Locksets nicht.

</details>

### 4.6 Places: Kontext- und Thread-Sensitivität

- **Place** = Tupel aus Aufruf- und Create-Stellen und der aktuellen Position, z. B. `(create@main, lock(mutex2)@thread1)`
- Dieselbe Funktion wird **pro Aufrufkontext getrennt** analysiert. Das ist wichtig bei Lock-Wrappern wie `vlc_mutex_lock(p)`.
- Aus dem Place ergibt sich der **abstrakte Thread**: das Präfix bis zur letzten `create`-Stelle
- `thread_entry` setzt das Lockset auf `{}`: **Jeder Thread startet ohne Locks.**

<details>
<summary>🎤 Sprechtext</summary>

- In C gibt es viele Lock-Wrapper. Ohne Kontextsensitivität würden alle Aufrufe von `vlc_mutex_lock(p)` zusammengeworfen, `p` könnte dann auf jedes Mutex zeigen, und es entstünde eine Flut von Fehlalarmen.
- Places sind kein eigener Pipeline-Schritt, sondern das **Framework**, auf dem Pointer-, Lockset- und Lock-Graph-Analyse laufen.

</details>

### 4.7 Non-Concurrency-Check (Create/Join + Common Locks)

- Frage: „Kann Stelle *p₁* (Thread 1) gleichzeitig mit Stelle *p₂* (Main) laufen?“
- **Common Locks:** Ist `Must(p₁) ∩ Must(p₂) ≠ {}`, schützt ein gemeinsames Lock beide Stellen → nicht nebenläufig
- **Create/Join** über eine Graphsuche auf der ICFA:
  - `has_path(create, p₂)`: Gibt es einen Weg vom `create` zur Lock-Stelle?
  - `on_all_paths(create, join, p₂)`: Liegt der passende `join` auf **allen** Wegen dorthin? (Dominatoren)
  - `in_loop(create)`: Wird der Thread in einer Schleife mehrfach erzeugt?

```mermaid
flowchart LR
    C["create(tid)"] --> L2["lock(mutex2)"] --> L1["lock(mutex1)"] --> U["unlock …"] --> J["join(tid)"]
    style J fill:#f8d7da
    style L1 fill:#fff3cd
```

- In Beispiel 1 liegt `join` **hinter** den Locks → kein Ausschluss → Zyklus bleibt bestehen
- Wenn `join` **vor** den Locks steht, dominiert er die Lock-Stelle → Zyklus wird verworfen → [Demo 1b](demo_varianten/example_1b_join_vorher.c) (gemessen: `cycles 1`, `potential deadlocks 0`)

<details>
<summary>🎤 Sprechtext</summary>

- **Non-Concurrency:** Dieser Check ist reine Kontrollflussanalyse. Ob der Join auf allen Pfaden liegt, ist eine Dominator-Frage, wie man sie aus dem Compilerbau kennt.
- Die Analyse ist **pfad-insensitiv**: Sie wertet keine Bedingungen aus. Ein `if (x) join` zählt deshalb nicht als sicherer Join. Das ist eine Quelle für False Positives ([Demo 1c](demo_varianten/example_1c_join_korreliert.c)).
- Überleitung: Damit sind alle Phasen besprochen. Jetzt gehen wir Beispiel 1 einmal komplett durch die Pipeline.

</details>

---

## 5. Beispiel 1 komplett durch die Pipeline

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

<details>
<summary>🎤 Sprechtext</summary>

- Kurz die Phasen in Erinnerung rufen und dabei auf die Spalten der Tabelle zeigen: Points-to, May, Must, Kante.
- **Live-Demo:** Ausgabe zeigen und „cycles 1, checks 1, deadlocks 1“ vorlesen.
- Optional, wenn Zeit bleibt: [Demo 1b](demo_varianten/example_1b_join_vorher.c) ausführen. Nur der `join` wurde verschoben, und schon ist es „deadlocks 0“. Das ist der Kontrollfluss-Effekt live.
- Bonus-Option: `--show-may-lock-sets` / `--show-must-lock-sets` zeigen die Locksets pro Programmstelle.

</details>

---

## 6. Was heißt „sound“?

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

<details>
<summary>🎤 Sprechtext</summary>

- Ein häufiges Missverständnis lautet: „sound heißt keine Fehlalarme“. Es ist umgekehrt. Sound heißt, dass **nichts übersehen** wird.
- Ein sound Tool, das nichts meldet, ist ein **Beweis** für Deadlock-Freiheit. Das ist der eigentliche Wert der Analyse.
- Die beiden folgenden Beispiele zeigen jeweils eine Grenze: einmal **außerhalb** des Modells (FN) und einmal den **Preis** der Überapproximation (FP).

</details>

---

## 7. Beispiel 2: False Negative – Join-vermittelter Deadlock

**Kernaussage:** Main wartet per `pthread_join` und hält dabei ein Mutex. Diese Wartebeziehung kennt der Lock-Graph nicht.

```c
pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_l1_l2(void *arg) {
    pthread_mutex_lock(&l1);
    pthread_mutex_lock(&l2);          // Kante l1 → l2
    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

static void *thread_l1(void *arg) {
    pthread_mutex_lock(&l1);          // Lockset {} → keine Kante
    pthread_mutex_unlock(&l1);
    return NULL;
}

int main(void) {
    pthread_t tid1, tid2;
    pthread_create(&tid1, NULL, thread_l1_l2, NULL);
    pthread_mutex_lock(&l2);
    pthread_create(&tid2, NULL, thread_l1, NULL);
    pthread_join(tid2, NULL);         // wartet, während l2 gehalten wird → keine Kante
    pthread_mutex_unlock(&l2);
    pthread_join(tid1, NULL);
    return 0;
}
```

**Wartekette (echter Deadlock):**

```text
Main ──join──▶ Thread 2 ──will l1──▶ Thread 1 ──will l2──▶ Main
                                                         (hält l2)
```

| Wartebeziehung | Im Lock-Graph? | Warum? |
|---|---|---|
| Thread 1: hält `l1`, will `l2` | ✔ `l1 → l2` | normale Lock-Kante |
| Thread 2: will `l1` | ✘ | sein Lockset ist `{}` (Thread startet leer) |
| Main: hält `l2`, wartet auf **Thread** | ✘ | `join` ist keine Lock-Operation |

<img src="images/example_2_output.png" width="380"/>

- `Number of cycles: 0` → **kein Kandidat, keine Meldung**, obwohl ein Deadlock existiert

<details>
<summary>🎤 Sprechtext</summary>

- Der Zyklus läuft **über einen Thread** und nicht nur über Locks. Main wartet auf Thread 2 und nicht auf ein Mutex.
- Der Lock-Graph kennt nur die Kante „Lock → Lock“. Die Kante „Lock → Thread → Lock“ fehlt.
- **Ist die Analyse damit unsound?** Nicht im Sinne des Papers. Der Soundness-Beweis bezieht sich auf Zyklen im Lock Allocation Graph aus **Threads und Mutexes**. Ein `join` ist dort keine Ressource. Das Beispiel liegt also **außerhalb des Modells**.
- Für die Praxis gilt trotzdem: „Kein Deadlock gemeldet“ heißt nur „kein **Mutex**-Deadlock“. Condition Variables, Joins und Endlosschleifen sind nicht abgedeckt. Das Paper nennt sie selbst als Future Work.
- Abhilfe wäre, `join` als Pseudo-Lock auf den Thread zu modellieren: Der Thread hält „sich selbst“ bis zum Ende, und `join` fordert ihn an. → [Details](docs/False_Positives_und_Negatives.md#fn-beispiel-2)

</details>

---

## 8. Beispiel 3: False Positive – Gate-Lock in einem anderen Thread

**Kernaussage:** Der Lock-Graph enthält einen Zyklus, aber `main` verhindert mit `l1`, dass die beiden Worker gleichzeitig in ihren kritischen Abschnitten sind.

```c
void* thread_l1_l2_l3(void*) {
  pthread_mutex_lock(&l1);
  pthread_mutex_lock(&l2);
  pthread_mutex_lock(&l3);            // May {l1,l2} → Kante l2 → l3
  pthread_mutex_unlock(&l3);
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l1);
  return NULL;
}

void* thread_l3_l2(void*) {
  pthread_mutex_lock(&l3);
  pthread_mutex_lock(&l2);            // May {l3}    → Kante l3 → l2
  pthread_mutex_unlock(&l2);
  pthread_mutex_unlock(&l3);
  return NULL;
}

int main(void) {
  pthread_t tid1, tid2;
  pthread_create(&tid1, NULL, thread_l1_l2_l3, NULL);
  pthread_mutex_lock(&l1);            // ── Gate geschlossen
  pthread_create(&tid2, NULL, thread_l3_l2, NULL);
  pthread_join(tid2, NULL);           //    Thread 2 lebt nur hier drin
  pthread_mutex_unlock(&l1);          // ── Gate offen
  pthread_join(tid1, NULL);
  return 0;
}
```

**Warum kein echter Deadlock?** Thread 2 existiert nur, solange `main` `l1` hält:

- Hat Thread 1 `l1` zuerst bekommen, dann kann `main` `l1` erst sperren, wenn Thread 1 fertig ist. Thread 2 startet also danach.
- Hat `main` `l1` zuerst bekommen, dann blockiert Thread 1 an `l1`. Thread 2 läuft vollständig durch und wird gejoint. Erst danach gibt `main` `l1` frei.

**Warum meldet die Analyse trotzdem einen Deadlock?** Beide Prüfungen des Non-Concurrency-Checks versagen:

| Kriterium | Ergebnis | Grund |
|---|---|---|
| Common Locks | `Must(T1) ∩ Must(T2) = {l1,l2} ∩ {l3} = {}` ✘ | `l1` hält **main**, nicht Thread 2. Thread 2 startet mit leerem Lockset |
| Create/Join | Thread 1 wird erst **nach** `create(tid2)` gejoint ✘ | Die Ordnung entsteht durch das **Mutex** und nicht durch den Kontrollfluss |

<img src="images/example_3_output.png" width="380"/>

- `cycles: 1`, `non-concurrency checks: 1`, `potential deadlocks 1` → **False Positive**
- Gegenprobe: Nehmen **beide Worker selbst** `l1` als Gate, wird der Zyklus verworfen → [Demo 3b](demo_varianten/example_3b_gemeinsamer_lock.c) (gemessen: `potential deadlocks 0`)

<details>
<summary>🎤 Sprechtext</summary>

- Das Common-Lock-Kriterium (Gate-Lock nach Havelund) funktioniert nur, wenn **beide** Threads das Gate **selbst** halten.
- In diesem Beispiel hält `main` das Gate **stellvertretend** für Thread 2. Das ist eine Happens-Before-Beziehung über drei Threads, und die thread-lokalen Locksets sehen sie nicht.
- Der Create/Join-Check sucht nur nach `join` auf Kontrollflusspfaden. Die Ordnung „Thread 1 muss auf `l1` warten“ ist aber eine **Synchronisations**ordnung und keine Kontrollflussordnung.
- Weitere Ursachen für FPs ([Details](docs/False_Positives_und_Negatives.md)):
  - **Pointer-Ungenauigkeit:** Locks in Listen oder auf dem Heap werden zu `⋆` („irgendein Lock“). Laut Paper ist das die **Hauptursache** in der Praxis (105 von 715 Debian-Programmen mit Fehlalarm).
    - [Demo 4](demo_varianten/example_4_pointer_fp.c): Ein Pointer `p` für zwei Locks. Mit flow-insensitiver Pointer-Analyse entstehen **91 Zyklen** und 1 Fehlalarm, mit flow-sensitiver 0.
  - **Pfad-Insensitivität:** Korrelierte `if`-Bedingungen werden nicht erkannt.
  - **Unlock bei mehrdeutigem Pointer:** Das Lockset wird nicht verkleinert.

</details>

---

## 9. Fazit

**Gemeinsame Ursache von FP und FN: die thread-lokale Sicht**

| | Thread-lokales Lockset / Kontrollfluss … | Folge |
|---|---|---|
| **Stärke** | Kein Aufzählen von Interleavings nötig | skaliert (bis ~40 KLOC) |
| **FN** (Bsp. 2) | Wartebeziehungen **zwischen** Threads (`join`) werden nicht modelliert | Deadlock außerhalb des Modells |
| **FP** (Bsp. 3) | Schutz durch ein Lock, das ein **anderer** Thread hält, wird nicht erkannt | Zyklus wird nicht verworfen |

**Einordnung der Ergebnisse (Paper, 715 Debian-Programme, 7,1 MLOC)**

- 262 Programme (2,6 MLOC) **bewiesen deadlockfrei** · 105 mit (vermutlich falschen) Alarmen · ≈ 49 % Timeout/Out-of-Memory (Limit: 30 min, 24 GB)
- Alle 8 künstlich eingebauten Deadlocks gefunden

**Bewertung**

- ✔ Erster **sound** statischer Deadlock-Analysator für realen C/Pthreads-Code
- ✔ Durch den Kontrollfluss-basierten Non-Concurrency-Check bleiben FPs trotz Soundness beherrschbar
- ✘ „Sound“ heißt hier nur: **keine übersehenen Mutex-Zyklen.** Join, Condition Variables und Schleifen sind nicht abgedeckt.
- ✘ Die Pointer-Analyse ist Flaschenhals (93 % der Laufzeit) und zugleich Hauptquelle von FPs
- ✘ **Lesson Learned:** Der Branch wird nicht weiterentwickelt (letzter Commit: Juli 2016, nie in `develop` gemergt). Für den Build waren Anpassungen an Bison 3.8 nötig.

<details>
<summary>🎤 Sprechtext</summary>

- Die Kernaussage in einem Satz: **Die thread-lokale Sicht entlang des Kontrollflusses macht die Analyse skalierbar und sound, und genau sie erzeugt die False Positives und die False Negatives außerhalb des Modells.**
- Für die Praxis: Wenn das Tool schweigt, ist das ein starkes Ergebnis für Mutexes. Ein Alarm muss dagegen manuell geprüft werden.
- Ausblick laut Paper: bessere Pointer-Analyse für Heap-Strukturen, Condition Variables, Java-Unterstützung und eine Terminationsanalyse für schleifenbedingte Deadlocks.
- Danke, Fragen?

</details>

---

## Anhang

### Quelle

Daniel Kroening, Daniel Poetzl, Peter Schrammel, Björn Wachter: **Sound Static Deadlock Analysis for C/Pthreads (Extended Version)**, arXiv:1607.06927, 2016.

### Nützliche Optionen (Branch `rebased-deadlock-analysis`)

| Option | Zeigt |
|---|---|
| `--show-deadlocks` | Statistik + potenzielle Deadlocks (mit `--xml-ui` ausführlich) |
| `--show-may-lock-sets` | May-Locksets pro Programmstelle |
| `--show-must-lock-sets` | Must-Locksets pro Programmstelle |
| `--show-goto-functions` | Das GOTO-Programm (Kontrollfluss nach der Vorverarbeitung) |
| `--flow-insensitive-value-set-analysis` | Pointer-Analyse flow-insensitiv wie im Paper (Default im Branch: flow-sensitiv) |

### Setup

Die vollständige Setup-Anleitung (WSL Ubuntu 22.04, Build-Fixes für Bison 3.8) steht in der [README.md](README.md#setup).

```bash
goto-cc example_1.c -o example_1.o
goto-instrument example_1.o --show-deadlocks
```
