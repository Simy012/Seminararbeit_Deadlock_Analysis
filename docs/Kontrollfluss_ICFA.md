# Vertiefung: Programmkontrollfluss in der Deadlock-Analyse

← zurück zur [Präsentations-README](../README_Praesentation.md)

Dieses Dokument erklärt ausführlich, **wie** CPROVER den Kontrollfluss eines C/Pthreads-Programms darstellt und **warum** jede Phase der Deadlock-Analyse darauf angewiesen ist. Abschnitts- und Abbildungsangaben beziehen sich auf das Paper (arXiv:1607.06927).

---

## Inhalt

1. [Warum Kontrollfluss?](#1-warum-kontrollfluss)
2. [Vorverarbeitung](#2-vorverarbeitung-sec-31)
3. [Die ICFA](#3-die-icfa-interprocedural-control-flow-automaton)
4. [Datenflussanalyse über der ICFA](#4-datenflussanalyse-über-der-icfa-abstrakte-interpretation)
5. [May- und Must-Lockset](#5-may--und-must-lockset)
6. [Places: Kontext und Threads](#6-places-kontext--und-thread-sensitivität)
7. [Non-Concurrency über Graphsuche](#7-non-concurrency-über-graphsuche-sec-5-appendix-b)
8. [Was der Kontrollfluss nicht sieht](#8-was-der-kontrollfluss-nicht-sieht)
9. [Demo-Varianten](#9-demo-varianten)

---

## 1. Warum Kontrollfluss?

Eine Lock-Graph-Kante `a → b` sagt aus: *An einer Programmstelle fordert ein Thread `b` an, während er `a` hält.* Um das zu berechnen, braucht man für **jede Programmstelle** die Menge der gehaltenen Locks. Diese Menge ist keine Eigenschaft einer Codezeile, sondern eine Eigenschaft der **Pfade**, auf denen die Zeile erreicht wird.

| Phase | Frage an den Kontrollfluss |
|---|---|
| May-/Must-Lockset | Welche `lock`/`unlock` liegen **auf den Pfaden** zu dieser Stelle? |
| Kontextsensitivität | Über welche **Aufrufkette** wurde die Stelle erreicht? |
| Thread-Zuordnung | Über welche **`pthread_create`-Stelle** wurde der Thread erzeugt? |
| Non-Concurrency | Liegt ein `join` **auf allen Pfaden** zwischen `create` und Lock? |
| Mehrfach-Threads | Liegt die `create`-Stelle **in einer Schleife**? |

Daraus folgt: **Die Präzision der gesamten Analyse ist durch die Präzision des Kontrollflussmodells beschränkt.** Fehlt im Modell eine Kante, kann die Analyse unsound werden. Enthält das Modell zu viele Kanten, entstehen False Positives.

---

## 2. Vorverarbeitung (Sec. 3.1)

Ziel der Vorverarbeitung ist ein **statisch vollständig bekannter** Graph.

### 2.1 Function-Pointer-Removal

```c
// vorher                     // nachher
fp();                         if (fp == f1)      f1();
                              else if (fp == f3) f3();
```

- Als Kandidaten kommen nur Funktionen in Frage, die **typkompatibel** sind **und** deren **Adresse irgendwo genommen** wird.
- Das ist sound, weil ein Funktionszeiger in C (ohne UB) nur auf solche Funktionen zeigen kann.
- Bei `pthread_create` verfolgt das Framework den Funktionszeiger zusätzlich selbst (`fpm`-Map in Fig. 7). So wird nur der tatsächlich gestartete Thread betreten, z. B. beim Wrapper `create_worker(func, arg)` aus memcached.

### 2.2 Return-Removal

- Funktionen mit mehreren `return` erhalten **einen** Exit-Knoten (`goto END`).
- Dadurch hat jede Funktion genau eine `func_exit`-Kante pro Aufrufstelle. Das vereinfacht das Zurückspringen in den richtigen Kontext.

---

## 3. Die ICFA (Interprocedural Control Flow Automaton)

### 3.1 CFA statt CFG

| CFG (klassisch) | CFA (hier) |
|---|---|
| Knoten = Basic Blocks / Anweisungen | Knoten = **Programmpositionen** |
| Kanten = Sprünge | Kanten = **Operationen** (`x=3`, `lock(m)`, `[a≠0]`) |

Bei einer CFA gehört jede Transferfunktion genau zu **einer Kante**. Die Analyse wird damit zu: *„Wende entlang jeder Kante die Transferfunktion an, vereinige an Knoten mit mehreren Vorgängern.“*

### 3.2 Inter-Funktions-Kanten

| Kante | Von → Nach | Bedeutung |
|---|---|---|
| `func_entry(args, params)` | Aufrufstelle → Funktionsanfang | Parameterübergabe |
| `func_exit` | Funktionsende → **alle** Aufrufstellen | Die Analyse folgt nur der passenden Rückkehr (über den Place) |
| `thread_entry(thr, arg, par)` | `create`-Stelle → **alle** möglichen Thread-Funktionen | Gefolgt wird nur der Kante, auf die `thr` zeigt |
| `thread_exit` | Thread-Ende → Stelle nach `create` | |
| `thread_join` | Thread-Ende → **alle** `join`-Stellen | |

`lock`, `unlock`, `create` und `join` sind **primitive Operationen**. Die glibc-Implementierung wird nicht analysiert, nur ihr semantischer Effekt.

### 3.3 ICFA zu Beispiel 1

```mermaid
flowchart LR
    subgraph MAIN[main]
        M0((0)) -->|"create(&tid, thread1)"| M1((1))
        M1 -->|"lock(mutex2)"| M2((2))
        M2 -->|"lock(mutex1)"| M3((3))
        M3 -->|"unlock(mutex1)"| M4((4))
        M4 -->|"unlock(mutex2)"| M5((5))
        M5 -->|"join(tid)"| M6((6))
    end
    subgraph T1[thread1]
        T0((10)) -->|"lock(mutex1)"| T1n((11))
        T1n -->|"lock(mutex2)"| T2((12))
        T2 -->|"unlock(mutex2)"| T3((13))
        T3 -->|"unlock(mutex1)"| T4((14))
    end
    M0 -. "thread_entry" .-> T0
    T4 -. "thread_join" .-> M6
```

> Die Knotennummern sind frei gewählt. Die echte interne Darstellung erhält man mit `goto-instrument --show-goto-functions`.

---

## 4. Datenflussanalyse über der ICFA (abstrakte Interpretation)

Alle Kernanalysen (Pointer, May, Must, Lock-Graph) sind Instanzen **eines** generischen Frameworks (Fig. 7):

```text
s  =  s₀  ⊔  ⨆ { T(e, p)(s(p))  |  Kante e führt von Place p nach p' }
```

- **Domäne D**: z. B. Mengen von Locks
- **Transferfunktion T(e, p)**: Effekt einer Kante, z. B. `lock(a)` fügt `vs(p,a)` hinzu
- **Join ⊔**: Vereinigung (May) oder Schnitt (Must) an Merge-Punkten
- Berechnet wird der **kleinste Fixpunkt** mit einem **Worklist-Algorithmus**.

**Terminierung:** Die Lock-Domäne `2^Objs ∪ {⋆}` ist endlich und die Transferfunktionen sind monoton. Darum stabilisiert sich auch eine Schleife nach endlich vielen Iterationen.

**Soundness (Appendix E.2):** MFP (Fixpunktlösung) ⊒ MOP (Meet-over-all-Paths) ⊒ konkrete Locksets. Das Lockset der Analyse ist also immer eine **Überapproximation** dessen, was ein Thread wirklich hält.

### Flow-sensitiv vs. flow-insensitiv

| Analyse | Variante | Begründung |
|---|---|---|
| Pointer | **flow-insensitiv** | Pointer können durch **andere** Threads geändert werden. Flow-insensitiv deckt automatisch alle Interleavings ab und ist dadurch sound (Rinard 2001). |
| May-/Must-Lockset, Lock-Graph | **flow-sensitiv** | Das Lockset eines Threads ändert **nur dieser Thread selbst**. Reihenfolge entlang des eigenen Kontrollflusses genügt, Interleavings müssen nicht betrachtet werden. |
| Dependency | flow- und kontext-insensitiv | billige Vorfilterung über Variablennamen |

> **Kernidee:** Die thread-lokale, flow-sensitive Lockset-Analyse ist der Grund, warum die Analyse **ohne Zustandsexplosion** auskommt. Gleichzeitig ist sie die Ursache der FP/FN-Effekte (siehe [False Positives & Negatives](False_Positives_und_Negatives.md)).

> **Implementierungsdetail:** Im Branch `rebased-deadlock-analysis` ist die Pointer-Analyse per Default die flow-sensitive Variante (`value_set_analysis_cst`). Die flow-insensitive Variante aus dem Paper wird mit `--flow-insensitive-value-set-analysis` aktiviert.

---

## 5. May- und Must-Lockset

### 5.1 Transferfunktionen (vereinfacht nach Fig. 8 und Fig. 15)

| Kante | May-Lockset (Fig. 8) | Must-Lockset (Fig. 15) |
|---|---|---|
| `lock(a)` | `s ∪ vs(p,a)` | `s ∪ vs(p,a)` **nur wenn** `\|vs(p,a)\| = 1` und `≠ {⋆}`, sonst `s` |
| `unlock(a)` | entfernt nur, wenn **eindeutig** ist, welches Lock freigegeben wird, sonst bleibt `s` | `s − vs(p,a)` (entfernt **alle** Kandidaten), bei `⋆`: `{}` |
| `thread_entry` | `{}` | `{}` |
| Merge-Punkt | `∪` | `∩` |

Die Asymmetrie ist gewollt:

- **May** soll *nichts verlieren*. Bei unklarem `unlock` wird deshalb nichts entfernt.
- **Must** soll *nichts behaupten, was nicht sicher ist*. Bei unklarem `lock` wird deshalb nichts hinzugefügt, bei unklarem `unlock` wird alles entfernt.

### 5.2 Verzweigung

```c
if (c)
    pthread_mutex_lock(&a);
pthread_mutex_lock(&b);
```

```mermaid
flowchart TD
    S["Start<br/>May={} Must={}"] -->|"[c]"| L["nach lock(a)<br/>May={a} Must={a}"]
    S -->|"[!c]"| M
    L --> M(("Merge"))
    M -->|"lock(b)"| B["vor lock(b):<br/>May = {a} ∪ {} = {a}<br/>Must = {a} ∩ {} = {}"]
```

- **Lock-Graph** (nutzt May): Kante `a → b`. Das ist korrekt, weil es einen Pfad gibt, auf dem `a` gehalten wird.
- **Non-Concurrency** (nutzt Must): `a` darf **nicht** als Schutz-Lock zählen, weil es auf dem `else`-Pfad nicht gehalten wird.

### 5.3 Warum May für Kanten und Must für den Ausschluss?

| Verwendung | Fehler, wenn falsch gewählt | Folge |
|---|---|---|
| Kanten aus **Must** statt May | Kante `a → b` fehlt | **unsound** (FN) |
| Ausschluss mit **May** statt Must | Zyklus wird wegen eines „vielleicht“ gehaltenen Locks verworfen | **unsound** (FN) |

Das Paper nennt das Tool **Jade**, das genau den zweiten Fehler macht (Sec. 9).

---

## 6. Places: Kontext- und Thread-Sensitivität

### 6.1 Definition

Ein **Place** ist ein Tupel `(ℓ₀, ℓ₁, …, ℓₙ)`:

- `ℓ₀ … ℓₙ₋₁` sind **Aufrufstellen** oder **`create`-Stellen**, also die Historie
- `ℓₙ` ist die aktuelle Programmposition

Beispiel aus dem Paper (Fig. 6): `(19, 49)` ist Position 49 in `func2`, aufgerufen an Stelle 19 in `main`. `(5, 29)` ist Position 29 in `thread()`, erzeugt an der `create`-Stelle 5.

### 6.2 Weitergabe entlang der Kanten (`next` in Fig. 7)

| Kante | Place-Update |
|---|---|
| `func_entry` / `thread_entry` | Einstiegsstelle anhängen (bei Rekursion: vorhandenes Präfix wiederverwenden) |
| `func_exit` / `thread_exit` / `thread_join` | die letzten zwei Elemente entfernen, Rücksprungstelle anhängen |
| innerhalb einer Funktion | letztes Element durch Zielposition ersetzen |

### 6.3 Abstrakter Thread

`get_thread(p)` ist das Präfix von `p` bis einschließlich der **letzten `create`-Stelle**. Beispiel 1:

| Lock | Place | Thread-ID |
|---|---|---|
| T1: `lock(mutex2)` | `(0, 11)` | `(0)` |
| Main: `lock(mutex1)` | `(2)` | `()` (Main) |

### 6.4 Warum ist das nötig? Lock-Wrapper

```c
void vlc_mutex_lock(vlc_mutex_t *p) {   // aus VLC (Fig. 1)
    pthread_mutex_lock(p);
}
vlc_mutex_lock(&a);  // Place (c1, …)
vlc_mutex_lock(&b);  // Place (c2, …)
```

- **Ohne** Kontext: `p` zeigt auf `{a, b}`. Jede Lock-Stelle sperrt dann scheinbar *a oder b*, und es entstehen viele falsche Kanten.
- **Mit** Places: `vs((c1,…), p) = {a}` und `vs((c2,…), p) = {b}`. Das Ergebnis ist präzise.

### 6.5 Implementierung

Places werden in einem **Trie** gespeichert, weil sie gemeinsame Präfixe teilen. Jeder Place erhält eine ID, und alle Analysen indizieren ihre Zustände über diese IDs (Fig. 16).

---

## 7. Non-Concurrency über Graphsuche (Sec. 5, Appendix B)

Jeder Zyklus im Lock-Graph ist zunächst nur ein Kandidat. Für jedes Kantenpaar `(p, p')` des Zyklus fragt die Cycle-Detection **lazy** (on demand) nach, ob die beiden Stellen nicht gleichzeitig ausgeführt werden können.

### 7.1 Algorithmus 3 (vereinfacht)

```text
non_concurrent(p1, p2):
  1. p1 == p2                         → true
  2. Must(p1) ∩ Must(p2) ≠ {}         → true   (Common Lock)
  3. i  := Länge gemeinsames Präfix von p1, p2
     ℓ1 := p1[i],  ℓ2 := p2[i]        (erste Stelle, an der sich die Historien trennen)
     r1 := has_path(ℓ1, ℓ2) ? unwind(p1, ℓ1, ℓ2) : true
     r2 := has_path(ℓ2, ℓ1) ? unwind(p2, ℓ2, ℓ1) : true
     return r1 ∧ r2
```

`unwind` prüft: Wurden **alle Threads, die auf dem Weg zu p1 erzeugt wurden**, auf **allen Pfaden** von `ℓ1` nach `ℓ2` wieder gejoint?

### 7.2 Graph-Primitive

| Funktion | Bedeutung | Umsetzung |
|---|---|---|
| `has_path(ℓ1, ℓ2)` | Gibt es einen Pfad? | Erreichbarkeit |
| `on_all_paths(ℓ1, ℓ2, ℓ3)` | Liegt `ℓ2` auf **jedem** Pfad von `ℓ1` nach `ℓ3`? | **Dominatoren** von `ℓ3` (mit `ℓ1` als Wurzel) |
| `in_loop(ℓ)` | Liegt `ℓ` auf einem Zyklus der ICFA? | Zykluserkennung |

Wenn weder `has_path(ℓ1,ℓ2)` noch `has_path(ℓ2,ℓ1)` gilt, liegen die Stellen in **sich ausschließenden Zweigen** (`then` und `else`). Sie sind dann automatisch nicht nebenläufig.

### 7.3 Durchgerechnet: Beispiel 1

- `p1 = (create, lock(mutex2)@T1)`, `p2 = (lock(mutex1)@main)`
- Must: `{mutex1} ∩ {mutex2} = {}` → weiter
- `ℓ1 = create`, `ℓ2 = lock(mutex1)` (beide in `main`)
- `has_path(create, lock(mutex1))` ✔ → `unwind`: Gibt es `join(tid)` auf allen Pfaden `create → lock(mutex1)`? **Nein**, der `join` kommt erst danach. → `r1 = false`
- **Ergebnis: nebenläufig** → Zyklus bleibt → `potential deadlocks 1`

### 7.4 Durchgerechnet: Beispiel 3 (False Positive)

- `p1 = (create₁, lock(l3)@T1)`, `p2 = (create₂, lock(l2)@T2)`
- Must: `{l1,l2} ∩ {l3} = {}` → weiter (`l1` hält **main**, nicht T2)
- `ℓ1 = create₁`, `ℓ2 = create₂`
- `has_path(create₁, create₂)` ✔ → `unwind`: `join(tid1)` auf allen Pfaden `create₁ → create₂`? **Nein** → `r1 = false`
- **Ergebnis: nebenläufig** → Zyklus bleibt → **False Positive**

### 7.5 Schleifen: `multiple_thread`

Ein Zyklus, dessen Kanten alle zum **selben abstrakten Thread** gehören, ist normalerweise kein Deadlock, denn ein Thread blockiert sich nicht zyklisch mit sich selbst. **Ausnahme:** Die `create`-Stelle liegt in einer Schleife oder Rekursion (`multiple_thread`). Dann steht ein abstrakter Thread für **mehrere** konkrete Threads, und der Zyklus bleibt erhalten:

```c
for (int i = 0; i < 2; i++)
    pthread_create(&t[i], NULL, worker, &cfg[i]);   // worker sperrt je nach cfg a→b oder b→a
```

Das ist Kontrollflusswissen (`in_loop`), ohne das die Analyse hier unsound wäre.

---

## 8. Was der Kontrollfluss nicht sieht

| Blinder Fleck | Folge | Beispiel |
|---|---|---|
| **Bedingungen werden nicht ausgewertet** (pfad-insensitiv) | korrelierte `if`s → FP | [Demo 1c](../demo_varianten/example_1c_join_korreliert.c) |
| **Synchronisationsordnung über Mutexes** (Gate in anderem Thread) | Ordnung wird nicht erkannt → FP | Beispiel 3 |
| **Warten auf Threads** (`join`) ist kein Lock | Wartezyklus fehlt im Lock-Graph → FN (außerhalb des Modells) | Beispiel 2 |
| **Terminierung** (Endlosschleife im kritischen Abschnitt) | nicht modelliert | Future Work im Paper |

---

## 9. Demo-Varianten

Die Dateien liegen in [`demo_varianten/`](../demo_varianten/). Alle Ergebnisse wurden mit dem Branch `rebased-deadlock-analysis` (Commit `abc1c23`) gemessen.

| Datei | Änderung gegenüber Beispiel 1/3 | Gemessen | Kontrollfluss-Effekt |
|---|---|---|---|
| `example_1b_join_vorher.c` | `join` **vor** den Locks in `main` | cycles 1, deadlocks **0** | `join` dominiert die Lock-Stelle → nicht nebenläufig |
| `example_1c_join_korreliert.c` | `join` und Locks hinter **gleicher** Bedingung | cycles 1, deadlocks **1** (FP) | `join` dominiert nicht, weil Bedingungen ignoriert werden |
| `example_3b_gemeinsamer_lock.c` | beide Worker sperren `l1` selbst | cycles 4, checks 4, deadlocks **0** | Must-Locksets teilen `l1` → Common Lock |
| `example_4_pointer_fp.c` | ein Pointer für zwei Locks | Default: deadlocks 0 · mit `--flow-insensitive-value-set-analysis`: cycles 91, deadlocks **1** (FP) | Pointer-Ungenauigkeit, siehe [FP-Dokument](False_Positives_und_Negatives.md#fp-pointer) |

```bash
goto-cc demo_varianten/example_1b_join_vorher.c -o 1b.o
goto-instrument 1b.o --show-deadlocks
goto-instrument 1b.o --show-goto-functions      # Kontrollfluss ansehen
```
