# Vertiefung: False Positives und False Negatives

← zurück zur [Präsentations-README](../README_Praesentation.md)

---

## Inhalt

1. [Begriffe: Sound, Complete, FP, FN](#1-begriffe)
2. [Woher kommen FP und FN grundsätzlich?](#2-woher-kommen-fp-und-fn-grundsätzlich)
3. [Gemeinsame Ursache: thread-lokale Locksets](#3-gemeinsame-ursache-thread-lokale-locksets)
4. [False Negative: Beispiel 2](#fn-beispiel-2)
5. [False Positive: Beispiel 3](#fp-beispiel-3)
6. [Weitere FP-Ursachen](#6-weitere-fp-ursachen)
7. [Übersicht](#7-übersicht)

---

## 1. Begriffe

|  | Analyse meldet Deadlock | Analyse meldet nichts |
|---|---|---|
| **Deadlock existiert** | True Positive | **False Negative** (übersehen) |
| **Kein Deadlock** | **False Positive** (Fehlalarm) | True Negative |

| Eigenschaft | Bedeutung |
|---|---|
| **Sound** | keine False Negatives. „Keine Meldung“ ist damit ein **Beweis** für Deadlock-Freiheit. |
| **Complete** | keine False Positives. Jede Meldung ist echt. |

> ⚠️ **Häufiger Irrtum:** „Sound heißt keine False Positives.“ Das ist **falsch**. Sound heißt *keine False Negatives*. Ein sound Tool **muss** mit False Positives rechnen.

**Warum nicht beides?** Deadlock-Freiheit ist eine nicht-triviale semantische Eigenschaft und nach dem Satz von Rice unentscheidbar. Eine terminierende Analyse muss also approximieren. Sie überapproximiert (sound, mit FP) oder unterapproximiert (complete, mit FN). Das Paper wählt die **Überapproximation**.

---

## 2. Woher kommen FP und FN grundsätzlich?

Die Analyse ersetzt die konkrete Programmsemantik durch eine **Abstraktion**. Jede Information, die bei der Abstraktion verloren geht, führt zu einem der beiden Fehler:

- **Überapproximation** (mehr Verhalten als real möglich) → **False Positive**
  - z. B. Pfade, die nie gemeinsam durchlaufen werden; Pointer-Ziele, die nie eintreten
- **Nicht modellierte Semantik** (Verhalten liegt außerhalb der Abstraktion) → **False Negative**
  - z. B. Warten auf Threads, Condition Variables, Endlosschleifen

Soundness gilt deshalb immer **relativ zum Modell**. Laut Paper (Abstract, Appendix E) gelten folgende Annahmen:

1. Das Programm hat **definiertes Verhalten** nach dem C-Standard.
2. Ein Deadlock ist ein **Zyklus im Lock Allocation Graph (LAG)**, der nur Threads und **Mutexes** enthält.
3. Pointer-Analyse und Non-Concurrency-Analyse sind korrekt.

---

## 3. Gemeinsame Ursache: thread-lokale Locksets

In der Lockset-Analyse gilt `thread_entry → {}`: **Jeder Thread startet mit leerem Lockset**, und sein Lockset wird **nur durch seine eigenen** `lock`/`unlock`-Operationen verändert.

| | Vorteil | Nachteil |
|---|---|---|
| Thread-lokal | keine Interleavings nötig → skalierbar | Beziehungen **zwischen** Threads fehlen |
| … bei Wartebeziehungen | – | Warten auf einen **Thread** (`join`) erzeugt keine Kante → **FN** |
| … bei Schutzbeziehungen | – | Schutz durch ein Lock, das ein **anderer** Thread hält, wird nicht erkannt → **FP** |

Beispiel 2 und Beispiel 3 sind **strukturell fast identisch**: In beiden hält `main` ein Lock, startet einen Thread und joint ihn, bevor es das Lock freigibt. Der Unterschied:

- In **Beispiel 2** braucht der gejointe Thread **dasselbe** Lock wie ein anderer Thread, der auf `main` wartet. Das ergibt einen Zyklus über `join` → **echter Deadlock, nicht erkannt**.
- In **Beispiel 3** sorgt das von `main` gehaltene Lock dafür, dass die beiden Worker **nicht gleichzeitig** laufen → **kein Deadlock, aber gemeldet**.

---

<a id="fn-beispiel-2"></a>
## 4. False Negative: Beispiel 2 (Join-vermittelter Deadlock)

### 4.1 Ablauf

```text
Main                 Thread 1 (l1_l2)        Thread 2 (l1)
 |-- create T1 ----->|
 |-- lock(l2) ✓      |
 |                   |-- lock(l1) ✓
 |-- create T2 -------------------------->|
 |                   |                    |-- lock(l1) ⏳ (T1 hält l1)
 |-- join(T2) ⏳     |                    |
 |                   |-- lock(l2) ⏳ (Main hält l2)
 X                   X                    X
```

### 4.2 Was die Analyse sieht

| Stelle | May-Lockset vorher | Kante |
|---|---|---|
| T1: `lock(l1)` | `{}` | – |
| T1: `lock(l2)` | `{l1}` | `l1 → l2` |
| T2: `lock(l1)` | `{}` (Thread startet leer) | – |
| Main: `lock(l2)` | `{}` | – |
| Main: `join(T2)` | `{l2}` | **keine**, denn `join` ist keine Lock-Operation |

→ Lock-Graph: nur `l1 → l2` → **kein Zyklus** → `Number of cycles: 0`

### 4.3 Der Zyklus im erweiterten Wartegraphen

```mermaid
flowchart LR
    Main -- "wartet (join)" --> T2
    T2 -- "will" --> l1
    l1 -- "gehalten von" --> T1
    T1 -- "will" --> l2
    l2 -- "gehalten von" --> Main
```

Der Zyklus enthält die Kante `Main → T2` (Warten auf einen **Thread**). Der LAG des Papers kennt nur `Lock → Thread` (Zuteilung) und `Thread → Lock` (Anforderung). Für diese Kante gibt es dort keinen Platz.

### 4.4 Ist die Analyse damit unsound?

- **Formal nein.** Der Soundness-Satz (Theorem E.4) lautet: *Hat der LAG einer Ausführung einen Zyklus, dann hat der Lock-Graph einen Zyklus c mit `all_concurrent(c)`.* Hier hat der LAG **keinen** Zyklus, weil `join` dort nicht vorkommt.
- **Praktisch ja.** Für den Anwender ist das Programm verklemmt und das Tool schweigt. Das Soundness-Versprechen gilt nur für **Mutex-Deadlocks**.

### 4.5 Mögliche Erweiterung

`join` als Lock modellieren: Jeder Thread hält ein Pseudo-Lock `T_i` von `thread_entry` bis `thread_exit`, und `pthread_join(T_i)` entspricht `lock(T_i)`. Dann entstünden die Kanten

- Main: `l2 → T2` (hält `l2`, „sperrt“ `T2`)
- T2: `T2 → l1` (hält sich selbst, will `l1`)
- T1: `l1 → l2`

→ Zyklus `l2 → T2 → l1 → l2` würde erkannt. (Eigene Überlegung, nicht im Paper.)

---

<a id="fp-beispiel-3"></a>
## 5. False Positive: Beispiel 3 (Gate-Lock in anderem Thread)

### 5.1 Lock-Graph

| Stelle | May vorher | Must vorher | Kanten |
|---|---|---|---|
| T1: `lock(l2)` | `{l1}` | `{l1}` | `l1 → l2` |
| T1: `lock(l3)` | `{l1,l2}` | `{l1,l2}` | `l1 → l3`, `l2 → l3` |
| T2: `lock(l2)` | `{l3}` | `{l3}` | `l3 → l2` |
| Main: `lock(l1)` | `{}` | `{}` | – |

→ Zyklus `l2 → l3 → l2` (`Size of largest lock set: 3` = `{l1,l2,l3}` in T1)

### 5.2 Non-Concurrency-Check scheitert

| Kriterium | Prüfung | Ergebnis |
|---|---|---|
| Common Lock | `Must(T1@lock(l3)) ∩ Must(T2@lock(l2)) = {l1,l2} ∩ {l3}` | `{}` → kein Ausschluss |
| Create/Join | `join(tid1)` auf allen Pfaden `create(tid1) → create(tid2)`? | nein → kein Ausschluss |

→ `potential deadlocks 1`, obwohl das Programm deadlockfrei ist.

### 5.3 Die fehlende Information

```text
main:   lock(l1) ── create(T2) ── join(T2) ── unlock(l1)
                    └──── T2 lebt komplett hier ────┘
T1:     lock(l1) ── lock(l2) ── lock(l3) ── … ── unlock(l1)
```

- T2 läuft nur, **während main `l1` hält**.
- T1 ist im kritischen Abschnitt nur, **während T1 `l1` hält**.
- Also können T1@`lock(l3)` und T2@`lock(l2)` nicht gleichzeitig auftreten.

Um das zu erkennen, müsste die Analyse über **drei** Threads schließen (main hält ein Gate *stellvertretend* für T2). Die Must-Locksets sind aber thread-lokal, und der Create/Join-Check betrachtet nur Kontrollflusspfade und keine Mutex-Ordnung.

### 5.4 Gegenprobe: Gate in den Workern selbst

Wenn **beide Worker** `l1` selbst sperren (und `main` nicht), gilt `Must ∩ Must = {l1}`. Der Zyklus wird verworfen (gemessen: `cycles 4`, `non-concurrency checks 4`, `potential deadlocks 0`). Das ist das Beispiel aus dem Paper (Fig. 4, Locks `m2`/`m3` geschützt durch `m1`). → [`example_3b_gemeinsamer_lock.c`](../demo_varianten/example_3b_gemeinsamer_lock.c)

---

## 6. Weitere FP-Ursachen

<a id="fp-pointer"></a>
### 6.1 Pointer-Ungenauigkeit (laut Paper die Hauptursache)

> Bei 105 von 715 Debian-Programmen meldet das Tool Alarme. Haupt­ursache ist die ungenaue Pointer-Analyse bei **dynamisch allokierten Datenstrukturen** (Locks in Listen, auf dem Heap). Solche Lock-Operationen werden *indeterminate* (`⋆`).

**a) Unbestimmte Locks `⋆`:** Ist das Ziel unbekannt, wird `⋆` gesperrt. Die Closure (Fig. 10) verbindet `⋆` mit **allen** anderen Locks, und dadurch entstehen viele Zyklen.

**b) Mehrdeutige Pointer** ([`example_4_pointer_fp.c`](../demo_varianten/example_4_pointer_fp.c)):

```c
static void *worker12(void *arg) {
    pthread_mutex_t *p;
    p = &m1; pthread_mutex_lock(p); pthread_mutex_unlock(p);
    p = &m2; pthread_mutex_lock(p); pthread_mutex_unlock(p);
    return NULL;
}
// worker21: dasselbe mit q, erst m2, dann m1
```

- Das Programm hält **nie** zwei Locks gleichzeitig → **kein Deadlock möglich**.
- **Flow-insensitive** Pointer-Analyse: `vs(p) = {m1, m2}` an **jeder** Stelle.
  - `lock(p)` → May-Lockset `{m1, m2}`
  - `unlock(p)` → nicht eindeutig, welches Lock freigegeben wird → May-Lockset **bleibt** `{m1, m2}` (das ist sound, aber ungenau)
  - zweites `lock(p)` → Kanten `m1 → m2`, `m2 → m1`, … in **beiden** Threads
  - Must-Lockset: `lock` mit `|vs| = 2` fügt nichts hinzu → `{}` → kein Common Lock
- → Zyklus, nebenläufig → **False Positive**
- **Gemessen:** mit `--flow-insensitive-value-set-analysis` ergeben sich `cycles 91`, `non-concurrency checks 1`, `potential deadlocks 1`. Die Cycle-Detection bricht nach dem ersten bestätigten Kandidaten ab, deshalb gibt es nur einen Check.
- Mit der Default-Einstellung des Branches (flow-sensitive Pointer-Analyse) ist `p` an jeder Stelle eindeutig: `cycles 0`, `potential deadlocks 0`. Das zeigt direkt, wie stark die Präzision der Pointer-Analyse das Ergebnis bestimmt.

### 6.2 Pfad-Insensitivität

```c
int seq = (argc > 1);
pthread_create(&tid, NULL, thread1, NULL);
if (seq) pthread_join(tid, NULL);
if (seq) { lock(mutex2); lock(mutex1); … }      // nur sequentiell
if (!seq) pthread_join(tid, NULL);
```

- Real: Die Locks in `main` laufen **nur**, wenn vorher gejoint wurde → deadlockfrei.
- Analyse: Es gibt in der ICFA einen Pfad `create → [!seq] → [seq] → lock`, auf dem kein `join` liegt. Die Bedingungen werden nicht ausgewertet. → `join` dominiert nicht → **FP** (gemessen: `potential deadlocks 1`). → [`example_1c_join_korreliert.c`](../demo_varianten/example_1c_join_korreliert.c)

### 6.3 Thread-Erzeugung in Schleifen

Wird ein Thread in einer Schleife erzeugt (`multiple_thread`), können zwei Kanten **desselben** abstrakten Threads einen Zyklus bilden. Ein `join` in jeder Iteration erkennt die Analyse (Appendix B, `loop_joined`). Werden die Instanzen aber auf andere Weise serialisiert, etwa durch ein Mutex oder ein Flag, bleibt der Zyklus bestehen → FP.

---

## 7. Übersicht

| Ursache | Art | Analysephase | Beispiel |
|---|---|---|---|
| `join`-Warten nicht im Lock-Graph | **FN** (außerhalb des Modells) | Lock-Graph-Modell | Beispiel 2 |
| Condition Variables, Semaphore, Endlosschleifen | **FN** (außerhalb des Modells) | Lock-Graph-Modell | – |
| Undefined Behaviour (z. B. wilde Pointer) | **FN** (Voraussetzung verletzt) | Pointer-Analyse | – |
| Gate-Lock in anderem Thread | **FP** | Non-Concurrency (thread-lokale Must-Locksets) | Beispiel 3 |
| Mehrdeutige / unbestimmte Pointer | **FP** | Pointer-Analyse, Lockset | Demo 4 |
| Korrelierte Bedingungen | **FP** | Kontrollfluss (pfad-insensitiv) | Demo 1c |
| Threads in Schleifen | **FP** | `multiple_thread` | – |

**Merksatz:** *Alles, was die Analyse nicht weiß, nimmt sie pessimistisch an (FP). Alles, was sie gar nicht modelliert, sieht sie nicht (FN).*
