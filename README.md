# Statische Deadlock-Analyse mit CPROVER


## Fahrplan

| Zeit | Thema | Leitfrage |
|---:|---|---|
| 0:00–0:45 | Einstieg | Was ist ein Deadlock und was prüft CPROVER statisch? |
| 0:45–3:15 | Beispiel 1: echter Lock-Order-Deadlock | Wie entsteht aus Locksets ein Zyklus? |
| 3:15–5:15 | Beispiel 2: Join-vermittelter Deadlock | Was bildet ein reiner Lock Graph nicht ab? |
| 5:15–7:45 | Beispiel 3: False Positive | Wie kann eine konservative Analyse einen künstlichen Zyklus erzeugen? |
| 7:45–9:30 | Vertiefung | Wie arbeiten Lockset-, Pointer- und Non-Concurrency-Analyse zusammen? |
| 9:30–10:00 | Fazit | Was kann die Analyse aussagen – und was nicht? |

## Drei Merksätze für den Vortrag

- **Lockset:** Welche Mutexes können bzw. müssen an einer Programmstelle gehalten werden?
- **Lock-Graph:** `A → B` bedeutet: Ein Thread kann `B` anfordern, während er `A` hält.
- **Zyklus:** Ein Zyklus ist ein *potenzieller* Deadlock. Die Non-Concurrency Analysis prüft, ob die beteiligten Lock-Operationen gleichzeitig ausführbar sein können.


Verwendet wird der `rebased-deadlock-analysis`-Branch im [CBMC/CPROVER-Repository](https://github.com/diffblue/cbmc). Grundlage der fachlichen Beschreibung ist das Paper **„Sound Static Deadlock Analysis for C/Pthreads“**.

Das Tool arbeitet **statisch**: Es muss keine konkrete Thread-Ausführung stattfinden. Die Beispiele zeigen die Idee der Analyse; erwartete Ergebnisse sind nicht mit einer bereits ausgeführten Messung des Branches gleichzusetzen.

---

# Was ist ein Deadlock?

Ein Deadlock beschreibt einen Zustand, in dem mehrere Threads aufgrund gegenseitiger Abhängigkeiten von Ressourcen in einem unauflösbaren Wartezustand verharren, wodurch die Fortsetzung ihrer Ausführung verhindert wird.

**Beispiel 1:**
<img src="images/Example_deadlock_simple.png" width="400"/>

<br>
<br>
<br>

**Situation vor dem Deadlock:**
<img src="images/Example_deadlock_vermeidbar.png" width="400"/>

<br>
<br>
<br>

**Zirkuläre Situation:**
<img src="images/Example_deadlock_circular.png" width="400"/>

# Teil 1 – Die drei Beispiele

## Beispiel 1: Echter Deadlock durch vertauschte Lock-Reihenfolge

**Kernaussage:** Zwei Threads erwerben dieselben Mutexes in unterschiedlicher Reihenfolge. Dadurch entsteht der Zyklus `mutex1 → mutex2 → mutex1`.

### Code

```c
#include <pthread.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread1(void *arg)
{
    pthread_mutex_lock(&mutex1);
    pthread_mutex_lock(&mutex2);

    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);
    return NULL;
}

int main(void)
{
    pthread_t tid;

    pthread_create(&tid, NULL, thread1, NULL);

    pthread_mutex_lock(&mutex2);
    pthread_mutex_lock(&mutex1);

    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);

    pthread_join(tid, NULL);
    return 0;
}
```

### Eine mögliche Deadlock-Ausführung

| Schritt | Thread 1 | Main-Thread |
|---:|---|---|
| 1 | sperrt `mutex1` | erzeugt Thread 1 |
| 2 | hält `mutex1` | sperrt `mutex2` |
| 3 | fordert `mutex2` an – **wartet** | hält `mutex2` |
| 4 | wartet auf `mutex2` | fordert `mutex1` an – **wartet** |

Beide Threads warten auf ein Mutex, das der jeweils andere hält. Diese Ausführung kommt nicht mehr voran.

### Sicht der Analyse

| Thread | Gehaltenes Mutex | Neu angefordert | Graphkante |
|---|---|---|---|
| Thread 1 | `mutex1` | `mutex2` | `mutex1 → mutex2` |
| Main | `mutex2` | `mutex1` | `mutex2 → mutex1` |

```text
mutex1 ──────▶ mutex2
   ▲              │
   └──────────────┘

Zyklus: mutex1 → mutex2 → mutex1
```

**Erwartetes Ergebnis:** Der Lock Graph enthält einen Zyklus. Die beiden Lock-Operationen können gleichzeitig erreichbar sein; es gibt keinen gemeinsamen Schutz-Lock und keine Join-Reihenfolge, die sie ausschließt. Der Zyklus bleibt daher ein potenzieller Deadlock.

**Beim Erklären hervorheben:** Nicht der Code allein „sieht“ den Deadlock. Die Analyse leitet aus den möglichen gehaltenen Locks die gerichteten Abhängigkeiten ab.

---

## Beispiel 2: Join-vermittelter Deadlock – Grenze des Mutex-Lock-Graphs

**Kernaussage:** Ein Thread wartet in `pthread_join`, während der gejointe Thread auf ein Mutex wartet, das von einem weiteren Thread gehalten wird. Dieser weitere Thread wartet seinerseits auf ein Mutex des Main-Threads.

### Code

```c
#include <pthread.h>

pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread_l1_l2(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&l1);
    pthread_mutex_lock(&l2);

    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

static void *thread_l1(void *arg)
{
    (void)arg;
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

### Eine mögliche Deadlock-Ausführung

| Schritt | Thread 1 (`thread_l1_l2`) | Main-Thread | Thread 2 (`thread_l1`) |
|---:|---|---|---|
| 1 | sperrt `l1` | erzeugt Thread 1 | – |
| 2 | hält `l1` | sperrt `l2` | – |
| 3 | hält `l1` | erzeugt Thread 2 | fordert `l1` an – **wartet** |
| 4 | fordert `l2` an – **wartet** | wartet in `pthread_join(tid2)` | wartet auf `l1` |

Die Wartekette lautet:

```text
Main wartet auf Thread 2 (pthread_join)
  └─ Thread 2 wartet auf l1
       └─ Thread 1 hält l1 und wartet auf l2
            └─ Main hält l2
```

### Sicht des Mutex-Lock-Graphs

- Thread 1 hält `l1`, während er `l2` anfordert: **`l1 → l2`**.
- Thread 2 fordert `l1` an, hält dabei aber kein anderes Mutex: **keine Lock-Graph-Kante**.
- Main hält `l2`, wartet aber mit `pthread_join` statt mit einem weiteren Mutex-Aufruf: **keine Lock-Graph-Kante**.

Es entsteht somit kein Mutex-Zyklus `l1 → l2 → l1`, obwohl die gezeigte Ausführung blockiert.

**Einordnung:** Das Beispiel ist ein *False Negative im weiteren Sinn*, wenn Deadlocks allgemein auch Join-vermittelte Warteketten umfassen. Es zeigt eine Grenze der hier betrachteten Mutex-Lock-Graph-Abstraktion – nicht automatisch einen Widerspruch zur im Paper formulierten Soundness-Aussage für das dort modellierte Analyseproblem. Das Paper modelliert `pthread_join` und verwendet Create-/Join-Beziehungen in der Non-Concurrency Analysis; `pthread_join` wird dadurch aber nicht selbst zu einer Mutex-Kante im Lock Graph. Die Aussage beschreibt die aus dem Paper rekonstruierte Lock-Graph-Sicht; ob und wie der konkrete Branch den Fall meldet, muss mit der tatsächlichen Tool-Ausgabe überprüft werden.

**Beim Erklären hervorheben:** Der Join ist für die Thread-Beziehung wichtig, aber der hier betrachtete Lock Graph bildet nur Abhängigkeiten zwischen Mutex-Erwerbungen ab.

---

## Beispiel 3: False Positive - ein Lock-Graph-Zyklus ohne realen Deadlock

**Kernaussage:** Die beiden Worker erzeugen die Lock-Reihenfolgen l2 → l3 und l3 → l2. Der daraus entstehende Zyklus ist jedoch nicht ausführbar: main verwendet l1 als Gate und ordnet damit die beiden Worker zeitlich.

### Code

```c
#include <pthread.h>
pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l3 = PTHREAD_MUTEX_INITIALIZER;

// False positive example.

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

### Sicht des Lock Graphs

- `thread_l1_l2_l3`: Beim Anfordern von `l3` werden `l1` und `l2` gehalten. Daraus entstehen unter anderem `l2 → l3`.
- `thread_l3_l2`: Beim Anfordern von `l2` wird `l3` gehalten. Daraus entsteht `l3 → l2`.

```text
l2 ──────▶ l3
 ▲          │
 └──────────┘

Zyklus: l2 → l3 → l2
```

### Warum gibt es trotzdem keinen Deadlock?

`main` sperrt `l1`, bevor `tid2` erzeugt wird, und wartet auf `tid2`, bevor `l1` wieder freigegeben wird:

- **Worker 1 erhält `l1` zuerst:** `main` kann `l1` erst sperren, nachdem Worker 1 alle drei Locks wieder freigegeben hat. Worker 2 wird also erst danach gestartet.
- **`main` erhält `l1` zuerst:** Worker 1 bleibt an `l1` stehen. Worker 2 wird gestartet und durch `pthread_join(tid2, ...)` beendet, bevor `main` `l1` freigibt. Erst danach kann Worker 1 weiterlaufen.

Die beiden widersprüchlichen Lock-Reihenfolgen können somit nicht gleichzeitig wirksam werden. Der Zyklus im zusammengeführten Lock Graph ist in diesem Programm ein **False Positive**.

**Bezug zum Paper:** Genau deshalb reicht die Cycle Detection allein nicht aus. Die Non-Concurrency Analysis soll Zyklus-Kanten ausschließen, deren zugehörige Lock-Operationen nicht gleichzeitig erreichbar sind. In diesem Beispiel entsteht die zeitliche Einschränkung durch `l1` in `main`; an den beiden für den Zyklus entscheidenden Lock-Stellen gibt es jedoch kein gemeinsames gehaltenes Mutex (`{l1, l2}` gegenüber `{l3}`). Ob der verwendete Branch diese zusätzliche Reihenfolge erkennt oder den Zyklus dennoch meldet, sollte mit seiner Ausgabe belegt werden.

**Beim Erklären hervorheben:** Ein Zyklus zeigt eine mögliche Lock-Reihenfolge-Inversion – nicht automatisch einen realisierbaren Deadlock.

---

# Teil 2 – Vertiefung: Was passiert zwischen den Beispielen?

## 1. Analyse-Pipeline im Überblick

Das Paper beschreibt mehrere Analysen, die aufeinander aufbauen. Die Abbildung vereinfacht die Datenflüsse; insbesondere wird die Non-Concurrency Analysis bei der Zyklusprüfung bedarfsweise abgefragt.

```mermaid
flowchart TD
    A[ C/Pthreads-Programm ] --> B[ Vorverarbeitung und ICFA ]
    B --> C[ Dependency Analysis ]
    C --> D[ Pointer Analysis ]
    D --> E[ May Lockset Analysis ]
    D --> F[ Must Lockset Analysis ]
    E --> G[ Lock-Graph-Konstruktion ]
    F --> H[ Non-Concurrency Analysis ]
    G --> I[ Cycle Detection ]
    H -. prüft Zyklus-Kanten .-> I
    I --> J[ Potenzieller Deadlock oder Zyklus verworfen ]
```

## 2. ICFA und Places – Kontrollfluss mit Thread- und Aufrufkontext

**ICFA** steht für *Interprocedural Control Flow Automaton*. Das Programm wird als Graph dargestellt:

- Knoten repräsentieren Programmpositionen (*Locations*).
- Kanten repräsentieren Operationen und Kontrollflussübergänge.
- Zusätzliche Kanten modellieren Funktionsaufruf/-rückkehr sowie Thread-Erzeugung, Thread-Eintritt, Thread-Ende und Join.

Ein **Place** verbindet eine Programmposition mit der Historie der Funktionsaufrufe und Thread-Erzeugungen, die zu ihr geführt hat. Dieselbe Funktion kann dadurch in unterschiedlichen Aufruf- oder Thread-Kontexten getrennt analysiert werden. Diese Kontext- und Thread-Sensitivität soll verhindern, dass nicht zusammengehörige Informationen unnötig vermischt werden.


*Paper: Abschnitt 3.1 und 3.2; insbesondere Abbildung 6 und die Erläuterung des Place-Konzepts.*

## 3. Dependency Analysis – irrelevante Anweisungen ausblenden

Die Pointer-Analyse kann teuer sein. Deshalb identifiziert die Dependency Analysis vorab Anweisungen, die die Ausdrücke in Lock-, Create- und Join-Operationen beeinflussen können.

Vereinfacht:

1. Start mit den Variablen in den Lock-Ausdrücken sowie den relevanten Thread-ID-Ausdrücken.
2. Zuweisungen mit gemeinsamen Variablenbezeichnern werden als potenziell abhängig markiert.
3. Die Variablen dieser Zuweisungen werden ergänzt; der Vorgang wird bis zu einem Fixpunkt wiederholt.
4. Abhängigkeiten über Argumente, Parameter, Rückgabewerte und Thread-Erzeugung werden ebenfalls verfolgt.

Die Analyse ist laut Paper context-insensitive und flow-insensitive. Sie dient der Effizienz und ersetzt nicht die anschließende Pointer-Analyse.

*Paper: Abschnitt 4, Algorithmus 1 und 2.*

## 4. Pointer Analysis – mögliche Ziele von Pointer-Ausdrücken

Die Pointer-Analyse bestimmt für Pointer-Ausdrücke eine Menge möglicher Speicherobjekte (*points-to set*). Für `pthread_mutex_lock(p)` ist dadurch bekannt, welche Mutex-Objekte `p` möglicherweise referenziert.

- **Eindeutiges Ziel:** `p` zeigt auf `m1` – die Analyse kann mit diesem Objekt arbeiten.
- **Mehrere mögliche Ziele:** `p` kann auf `m1` oder `m2` zeigen – beide müssen konservativ berücksichtigt werden.
- **Unbestimmtes Ziel:** Das Paper verwendet `⋆` für nicht genauer bestimmbare Objekte und behandelt solche Fälle konservativ.

Die Pointer-Analyse des Papers ist **flow-insensitive**, aber in das kontext- und thread-sensitive Framework eingebettet. Flow-insensitive bedeutet hier, dass die Analyse die Reihenfolge der Zuweisungen für diese Pointer-Information nicht präzise unterscheidet. Das kann zusätzliche mögliche Ziele ergeben.

*Paper: Abschnitt 3.4; die Rolle der Pointer-Analyse für False Positives wird auch in Abschnitt 7 und 10 diskutiert.*

## 5. May Lockset und Must Lockset

Ein Lockset beschreibt die Locks, die an einer Programmposition gehalten werden können bzw. müssen.

| Analyse | Bedeutung | Verwendung im Paper |
|---|---|---|
| **May Lockset** | Locks, die möglicherweise gehalten werden | Grundlage der Lock-Graph-Konstruktion |
| **Must Lockset** | Locks, die sicher gehalten werden | Erkennt gemeinsame Schutz-Locks in der Non-Concurrency Analysis |

Beispiel für einen einfachen, eindeutigen Kontrollfluss:

```text
Aktion                  Lockset danach
lock(x)                 {x}
lock(y)                 {x, y}
unlock(y)               {x}
unlock(x)               {}
```

Bei Pointer-Ausdrücken mit mehreren möglichen Zielen ist `unlock` schwieriger: Das Tool darf nicht einfach alle möglichen Ziele aus der Lockset entfernen, denn ein konkreter `pthread_mutex_unlock` gibt nur ein Mutex frei. Die May-Analyse entfernt ein Lock deshalb nur dann eindeutig, wenn die Pointer-Information dies zulässt; bei Mehrdeutigkeit bleibt die abstrakte Menge konservativ.

*Paper: Abschnitt 3.5 und Abbildung 8.*

## 6. Lock Graph und Zyklenerkennung

Ein Knoten entspricht einem Mutex-Objekt. Eine Kante `A → B` steht für eine Lock-Operation, die `B` anfordert, während `A` möglicherweise bereits gehalten wird.

Formal speichert das Paper eine Kante mit dem zugehörigen Place:

```text
(A, place, B)
```

Für jeden Lock-Aufruf werden mögliche gehaltene Locks aus der May Lockset mit möglichen Zielobjekten aus der Pointer-Analyse kombiniert. Daher können bei unpräzisen Pointer-Informationen zusätzliche Kanten entstehen.

Ein gerichteter Zyklus wie `A → B → A` ist ein Kandidat für eine zyklische Lock-Abhängigkeit. Er beweist für sich allein noch keinen konkreten Deadlock: Die beteiligten Programmstellen müssen auch in zueinander passenden Ausführungskontexten gleichzeitig erreichbar sein können.

*Paper: Abschnitt 6.1 und 6.2; Abbildungen 9 und 10.*

## 7. Non-Concurrency Analysis – kann der Zyklus überhaupt gleichzeitig auftreten?

Die Non-Concurrency Analysis versucht, unmögliche Kombinationen von Lock-Operationen aus dem Zyklus auszuschließen. Das Paper nennt zwei Kriterien:

1. **Common Locks:** Wenn zwei relevante Programmstellen jeweils ein gemeinsames Mutex sicher halten, können sie nicht gleichzeitig erreicht werden. Dafür wird die Schnittmenge der Must Locksets betrachtet.
2. **Create/Join-Beziehungen:** Die ICFA wird untersucht, um festzustellen, ob ein Thread bereits gejoined sein muss, bevor die andere Programmstelle erreicht werden kann.

Die Prüfung findet bedarfsweise während der Zyklusprüfung statt. Sie reduziert False Positives, indem sie Zyklen verwirft, deren Kanten nicht gleichzeitig auftreten können.

*Paper: Abschnitt 5, Algorithmus 3, sowie Abschnitt 6.2.*

## 8. Aussagekraft und Grenzen

- **Soundness im Paper:** Die Autoren beschreiben ihren Ansatz als sound für Programme mit definiertem Verhalten gemäß C-Standard und im Rahmen des betrachteten C/Pthreads-Analysemodells.
- **False Positives:** Konservative Points-to- und Lockset-Informationen können zusätzliche Kanten und damit Zyklen erzeugen, die in keiner konkreten Ausführung als Deadlock auftreten.
- **Grenze des Lock-Graph-Modells:** Der Lock Graph bildet Lock-Erwerbsreihenfolgen ab. Nicht jede denkbare Warteabhängigkeit lässt sich allein als Mutex-Zyklus darstellen; Beispiel 2 illustriert diese Abgrenzung.
- **Aufwand:** Laut Evaluation ist die Pointer-Analyse der mit Abstand größte Laufzeitfaktor.

### Zahlen aus der Paper-Evaluation

| Angabe | Ergebnis |
|---|---:|
| Untersuchte Debian-C-Programme | 715 |
| Gesamtumfang | 7,1 MLOC |
| Zusätzlich mit Deadlocks versehene Programme | 8 |
| Erkannte eingefügte Deadlocks | 8 von 8 |
| Programme, für die Deadlock-Freiheit bewiesen wurde | 262 |

Die Zahlen beziehen sich auf die Benchmarks und Rahmenbedingungen der Veröffentlichung, nicht auf den hier verwendeten Branch oder die drei Beispiele dieser README.

---

## Fazit für den Vortrag

**CPROVER leitet mögliche Lock-Abhängigkeiten statisch aus Pointer- und Lockset-Informationen ab, sucht Zyklen im Lock Graph und prüft anschließend, ob deren Lock-Operationen gleichzeitig ausführbar sein können.** Die Beispiele zeigen die drei wichtigen Perspektiven:

1. Ein real möglicher Deadlock erzeugt einen plausiblen Lock-Graph-Zyklus.
2. Eine Wartekette über `pthread_join` kann außerhalb des Mutex-Zyklus-Modells liegen.
3. Konservative Abstraktionen können zusätzliche Kanten und damit False-Positive-Kandidaten erzeugen.

## Quelle

Daniel Kroening, Daniel Poetzl, Peter Schrammel und Björn Wachter: **Sound Static Deadlock Analysis for C/Pthreads (Extended Version)**, arXiv:1607.06927, 2016. Besonders relevant: Abschnitt 3 (Analyseframework, Pointer- und Lockset-Analysen), Abschnitt 4 (Dependency Analysis), Abschnitt 5 (Non-Concurrency Analysis), Abschnitt 6 (Lock Graph Analysis) sowie Abschnitte 7 und 10 (Evaluation und Schlussfolgerungen).
