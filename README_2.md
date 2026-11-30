# Seminararbeit: Statische Deadlock-Analyse mit CPROVER

## Ziel und Rahmen

Diese Ausarbeitung erklärt die statische Deadlock-Analyse aus dem Paper **„Sound Static Deadlock Analysis for C/Pthreads“** anhand von drei kleinen C-Beispielen:

1. ein echter, durch eine Lock-Reihenfolge-Inversion verursachter Deadlock,
2. ein Join-vermittelter Deadlock, den die Lock-Graph-Analyse nicht abbildet,
3. ein False Positive aufgrund einer konservativen Pointer- und Lockset-Approximation.

Verwendet wird die Implementierung im CPROVER-Framework, Branch `rebased-deadlock-analysis` (CBMC/CPROVER-Projekt: <https://github.com/diffblue/cbmc>). Die Beispiele sind auf die im Paper beschriebene Analyse von C/Pthreads ausgerichtet. Die README beschreibt die erwartete Analyse nach dem Paper; konkrete Meldungen und die genaue Ausgabe sind mit dem verwendeten Branch zu verifizieren.

## Prinzip der Analyse

CPROVER untersucht den C-Code statisch. Es muss also keine konkrete Thread-Ausführung stattfinden. Vereinfacht besteht die Pipeline aus folgenden Schritten (Paper, Abschnitt 2 und Abbildung 3):

1. **Vorverarbeitung und ICFA:** Funktionspointer-Aufrufe werden auf mögliche Ziele zurückgeführt und mehrere Funktionsrücksprünge vereinheitlicht. Anschließend wird das Programm als *Interprocedural Control Flow Automaton* (ICFA) dargestellt. Darin werden neben normalen Kontrollflusskanten auch Funktionsaufrufe, Thread-Erzeugungen und Thread-Joins modelliert.
2. **Dependency Analysis:** Ermittelt, welche Zuweisungen und Funktionsübergänge die Ausdrücke in `pthread_mutex_lock`, `pthread_create` und `pthread_join` beeinflussen können. Dadurch kann die folgende Pointer-Analyse irrelevante Programmteile auslassen.
3. **Pointer Analysis:** Ermittelt für Mutex-Pointer die Menge möglicher Zielobjekte (*points-to set*). Die im Paper verwendete Analyse ist flow-insensitive, aber kontext- und thread-sensitiv.
4. **Lockset-Analysen:** Die **May Lockset Analysis** berechnet, welche Locks an einer Programmstelle möglicherweise gehalten werden. Die **Must Lockset Analysis** berechnet, welche Locks dort sicher gehalten werden.
5. **Lock-Graph-Konstruktion:** Für einen Lock-Aufruf wird für jedes möglicherweise bereits gehaltene Lock eine gerichtete Kante zum neu angeforderten Lock angelegt.
6. **Cycle Detection und Non-Concurrency Analysis:** Zunächst werden Zyklen im Lock Graph gesucht. Danach prüft die Non-Concurrency Analysis, ob die zugehörigen Lock-Operationen überhaupt gleichzeitig ausführbar sein können. Dafür berücksichtigt sie gemeinsame sicher gehaltene Locks sowie `pthread_create`/`pthread_join`-Beziehungen.

### Lockset und Lock Graph

Ein **Lockset** ist die abstrakte Menge der Locks, die an einer Programmstelle gehalten werden können bzw. müssen:

- **May Lockset:** Ein Lock kann gehalten werden.
- **Must Lockset:** Ein Lock wird sicher gehalten.

Ein Lock ist ein Knoten im **Lock Graph**. Wenn ein Thread `m2` anfordert, während er `m1` möglicherweise bereits hält, entsteht die Kante `m1 -> m2`. Die Kante steht also für eine mögliche Erwerbsreihenfolge, nicht für eine bereits beobachtete Wartebeziehung.

Ein Zyklus wie `m1 -> m2 -> m1` ist ein **potenzieller** Deadlock. Er wird nur als solcher beibehalten, wenn die zugehörigen Lock-Operationen nach der Non-Concurrency Analysis miteinander vereinbar sind. Ein Zyklus allein beweist daher noch keinen konkreten Deadlock.

---

## Beispiel 1: Einführungsbeispiel – echter Lock-Order-Deadlock

### Code

```c
#include <pthread.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;

static void *thread1(void *arg)
{
    (void)arg;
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

### Mögliche Interleaving-Ausführung

| Schritt | Thread 1 | Main-Thread |
|---|---|---|
| 1 | `lock(mutex1)` – erfolgreich | Thread wird erzeugt |
| 2 | hält `mutex1` | `lock(mutex2)` – erfolgreich |
| 3 | `lock(mutex2)` – blockiert | hält `mutex2` |
| 4 | wartet auf `mutex2` | `lock(mutex1)` – blockiert |

Beide Threads warten auf ein Mutex, das der jeweils andere hält. Die Ausführung kann nicht fortgesetzt werden.

### Was erkennt CPROVER?

- Thread 1 erzeugt die Abhängigkeit `mutex1 -> mutex2`.
- Der Main-Thread erzeugt die Abhängigkeit `mutex2 -> mutex1`.
- Im Lock Graph entsteht der Zyklus `mutex1 -> mutex2 -> mutex1`.
- Die beiden Lock-Operationen können gleichzeitig erreichbar sein; es gibt hier weder ein gemeinsames Schutz-Lock noch eine Join-Reihenfolge, die sie ausschließt.

**Erwartung:** Das Tool meldet einen potenziellen Deadlock. Der Zyklus entspricht einer tatsächlich möglichen Deadlock-Ausführung.

---

## Beispiel 2: False Negative im weiteren Sinn – Deadlock durch `pthread_join`

Dieses Beispiel zeigt eine Grenze der Lock-Graph-Abstraktion: Der Deadlock entsteht durch eine Kombination aus Mutex-Warten und einem `pthread_join`. Im Lock Graph entsteht jedoch kein Zyklus zwischen Mutexen.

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

### Mögliche Deadlock-Ausführung

| Schritt | Thread 1 (`thread_l1_l2`) | Main-Thread | Thread 2 (`thread_l1`) |
|---|---|---|---|
| 1 | sperrt `l1` | erzeugt Thread 1 | – |
| 2 | hält `l1` | sperrt `l2` | – |
| 3 | hält `l1` | erzeugt Thread 2 | versucht `l1`, blockiert |
| 4 | versucht `l2`, blockiert | wartet in `pthread_join(tid2)` | wartet auf `l1` |

Damit entsteht eine Wartekette:

`Main --join wartet auf--> Thread 2 --wartet auf l1--> Thread 1 --wartet auf l2--> Main`

### Warum kann die Lock-Graph-Analyse dies übersehen?

Der Lock Graph enthält die Abhängigkeit `l1 -> l2` aus Thread 1. Thread 2 fordert zwar `l1` an, hält dabei aber kein anderes Mutex; deshalb entsteht keine zweite Lock-Kante. Der Main-Thread wartet in `pthread_join`, fordert dabei aber kein weiteres Mutex an. Das Join-Warten wird in diesem Verfahren zur Analyse von Thread-Beziehungen und Nicht-Konkurrenz verwendet, nicht als Mutex-Kante im Lock Graph.

Es entsteht somit kein Mutex-Zyklus `l1 -> l2 -> l1`, obwohl das Programm in der beschriebenen Interleaving-Ausführung hängen bleibt.

**Einordnung:** Das ist ein False Negative, wenn „Deadlock“ allgemein jede zyklische Warteabhängigkeit einschließlich `pthread_join` umfasst. Es ist aber kein Gegenbeispiel zur engeren, im Paper operationalisierten Erkennung von Deadlocks durch zyklische Mutex-Erwerbsreihenfolgen. Diese Abgrenzung sollte im Vortrag ausdrücklich genannt werden: Das Paper baut einen Lock Graph und keinen allgemeinen Wait-for-Graph für alle blockierenden Operationen.

---

## Beispiel 3: False Positive – unpräzise Pointer- und May-Lockset-Information

Dieses Beispiel enthält zur Laufzeit keinen verschachtelten Lock-Erwerb: Jedes Mutex wird freigegeben, bevor das nächste angefordert wird. Die flow-insensitive Pointer-Analyse kann die zeitliche Zuordnung der Pointer-Zuweisungen jedoch verlieren.

### Code

```c
#include <pthread.h>

pthread_mutex_t m1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t m2 = PTHREAD_MUTEX_INITIALIZER;

static void *worker12(void *arg)
{
    (void)arg;
    pthread_mutex_t *p;

    p = &m1;
    pthread_mutex_lock(p);
    pthread_mutex_unlock(p);

    p = &m2;
    pthread_mutex_lock(p);
    pthread_mutex_unlock(p);
    return NULL;
}

static void *worker21(void *arg)
{
    (void)arg;
    pthread_mutex_t *q;

    q = &m2;
    pthread_mutex_lock(q);
    pthread_mutex_unlock(q);

    q = &m1;
    pthread_mutex_lock(q);
    pthread_mutex_unlock(q);
    return NULL;
}

int main(void)
{
    pthread_t t1, t2;

    pthread_create(&t1, NULL, worker12, NULL);
    pthread_create(&t2, NULL, worker21, NULL);

    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    return 0;
}
```

### Tatsächliches Laufzeitverhalten

Beide Worker halten zu jedem Zeitpunkt höchstens ein Mutex. Sie geben das erste Mutex frei, bevor sie das zweite anfordern. Deshalb entsteht keine Situation, in der ein Thread ein Mutex hält und auf das jeweils vom anderen Thread gehaltene Mutex wartet. Die unterschiedliche Reihenfolge allein verursacht hier keinen Deadlock.

### Wie kann trotzdem ein Zyklus entstehen?

1. Die Pointer-Analyse ist flow-insensitive. Für `p` kann sie daher die Zielmenge `{m1, m2}` bestimmen; für `q` ebenso. Sie unterscheidet bei der Pointer-Information nicht zuverlässig zwischen der ersten und der zweiten Zuweisung.
2. Die May Lockset Analysis berücksichtigt bei `lock(p)` zunächst beide möglichen Mutex-Objekte. Ihre abstrakte Lockset-Menge kann dadurch `{m1, m2}` enthalten.
3. Beim anschließenden `unlock(p)` kann die Analyse nicht eindeutig bestimmen, welches der beiden möglichen Objekte tatsächlich freigegeben wurde. Gemäß der im Paper beschriebenen konservativen Transferfunktion wird die Menge bei mehrdeutiger Zuordnung nicht einfach vollständig geleert (Paper, Abbildung 8).
4. Beim nächsten `lock(p)` können dadurch Abhängigkeiten zwischen den möglichen gehaltenen und den möglichen neu angeforderten Locks entstehen. Insbesondere können die Kanten `m1 -> m2` und `m2 -> m1` in den Lock Graph gelangen.
5. Da die beiden Worker unabhängig erzeugt werden und ihre relevanten Stellen gleichzeitig ausführbar sind, kann die Non-Concurrency Analysis diesen Zyklus nicht allein durch eine Join-Reihenfolge ausschließen.

**Erwartung:** Der Lock Graph kann den Zyklus `m1 -> m2 -> m1` enthalten, obwohl das konkrete Programm keine verschachtelte Lock-Anforderung dieser Reihenfolge ausführt. Wird dieser Zyklus vom verwendeten Branch bis zur Ausgabe als potenzieller Deadlock weitergeführt, ist das ein False Positive.

**Wichtiger Testhinweis:** Dieses Beispiel ist aus der im Paper beschriebenen flow-insensitiven Pointer-Analyse und der konservativen May-Lockset-Transferfunktion abgeleitet. Ob der konkrete Branch genau diesen Alarm ausgibt, muss praktisch geprüft und mit der tatsächlichen Tool-Ausgabe dokumentiert werden. Falls kein Alarm entsteht, sollte das Beispiel nicht als beobachteter False Positive präsentiert werden.

---

## Vergleich der drei Beispiele

| Beispiel | Tatsächliche Situation | Erwartetes Analyseverhalten | Erklärtes Konzept |
|---|---|---|---|
| 1. Einführung | Deadlock ist möglich | Zyklus wird gemeldet | Lockset, Lock Graph, Cycle Detection |
| 2. False Negative | Join-vermittelter Deadlock ist möglich | Kein Mutex-Zyklus; daher voraussichtlich keine Meldung | Grenze der Lock-Graph-Abstraktion |
| 3. False Positive | Kein Deadlock, da jedes Mutex vor dem nächsten freigegeben wird | Konservative Pointer-/May-Lockset-Information kann einen Zyklus erzeugen | Flow-insensitive Pointer-Analyse und Überapproximation |

## Einordnung nach dem Paper

Das Paper betont den Zielkonflikt zwischen Soundness, Präzision und Skalierbarkeit. Die Analyse arbeitet konservativ, damit mögliche Lock-Abhängigkeiten nicht zu früh ausgeschlossen werden. Diese Überapproximation kann jedoch False Positives verursachen. Die Autoren nennen insbesondere Ungenauigkeiten der Pointer-Analyse bei dynamisch verwalteten Datenstrukturen als wichtige Ursache für Fehlalarme (Abschnitte 7 und 10).

In der Evaluation wurden acht Programme mit bekannten Deadlocks ergänzt; alle acht wurden als potenzielle Deadlocks erkannt. Für einen Teil der als deadlock-frei angenommenen Programme wurden ebenfalls Alarme gemeldet, die die Autoren überwiegend als wahrscheinlich spurious einordnen. Die Pointer-Analyse war laut Evaluation der größte Laufzeitfaktor.

Die Soundness-Aussage des Papers ist im Kontext des dort modellierten C/Pthreads-Deadlock-Problems zu verstehen. Das Verfahren konzentriert sich auf Mutex-Erwerbsreihenfolgen. Es ist nicht mit einer vollständigen Analyse aller denkbaren blockierenden Operationen oder aller Ursachen für Nicht-Terminierung gleichzusetzen.

## Vorschlag für die 10-Minuten-Präsentation

- **1 Minute:** Ziel der statischen Analyse und Definition eines Lock-Order-Deadlocks.
- **3 Minuten:** Einführungsbeispiel; aus den Locksets die Kanten `m1 -> m2` und `m2 -> m1` herleiten.
- **2 Minuten:** False Negative; den Join-vermittelten Wartezyklus zeigen und erklären, weshalb kein Mutex-Zyklus entsteht.
- **3 Minuten:** False Positive; tatsächliche Ausführung und abstrakte Pointer-/May-Lockset-Sicht gegenüberstellen.
- **1 Minute:** Fazit: Lock Graphs machen Lock-Reihenfolgen sichtbar, aber die Qualität hängt von Pointer-Präzision und der modellierten Klasse von Synchronisationsoperationen ab.

Für die Vorführung sollten pro Beispiel der verwendete Aufruf des Tools, die tatsächliche Ausgabe und die eigene Interpretation getrennt festgehalten werden. Eine erwartete Meldung sollte nicht als tatsächlich beobachtetes Tool-Ergebnis ausgegeben werden.

## Quelle

Daniel Kroening, Daniel Poetzl, Peter Schrammel und Björn Wachter: **Sound Static Deadlock Analysis for C/Pthreads (Extended Version)**, arXiv:1607.06927, 2016. Besonders relevant: Abschnitt 3 (Analyseframework, Pointer- und Lockset-Analysen), Abschnitt 4 (Dependency Analysis), Abschnitt 5 (Non-Concurrency Analysis), Abschnitt 6 (Lock Graph Analysis) sowie Abschnitte 7 und 10 (Evaluation und Schlussfolgerungen).
