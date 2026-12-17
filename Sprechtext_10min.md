# Sprechtext – Statische Deadlock-Analyse mit CPROVER (ca. 10 Minuten)

> Grundlage: README.md. Richtwert ca. 130–140 Wörter pro Minute.
> Die Zeitmarken in eckigen Klammern sind Orientierungspunkte. Die Abschnittsnummern entsprechen der README.

---

### Einstieg · [0:00]

Hallo zusammen. In meinem Vortrag geht es um statische Deadlock-Analyse für C-Programme mit Pthreads. Grundlage ist das Paper „Sound Static Deadlock Analysis for C/Pthreads“ von Kroening, Poetzl, Schrammel und Wachter aus dem Jahr 2016. Die Autoren haben ihr Verfahren im CPROVER-Framework umgesetzt, also im Umfeld von CBMC. Genau diesen Branch habe ich gebaut und mit eigenen Beispielen ausprobiert.

### 1. Motivation · [0:25]

Zuerst die Frage: Was ist ein Deadlock? Ein Deadlock liegt vor, wenn mehrere Threads gegenseitig auf Ressourcen warten, die jeweils ein anderer Thread hält. Keiner kommt mehr weiter, das Programm hängt.

Das Tückische daran ist, dass ein Deadlock nur bei einem ganz bestimmten Schedule auftritt. Man kann ein Programm hundertmal testen, sogar mit voller Zeilenabdeckung, und der Fehler zeigt sich nie. Hier setzt die statische Analyse an: Sie führt das Programm gar nicht aus, sondern betrachtet alle möglichen Schedules auf einmal.

### 2. Beispiel 1: Vertauschte Lock-Reihenfolge · [1:00]

Schauen wir uns das klassische Beispiel an. Es gibt zwei Mutexes. Thread 1 sperrt erst mutex1 und dann mutex2. Der Main-Thread macht es genau umgekehrt: erst mutex2, dann mutex1.

Im ungünstigen Fall sperrt Main mutex2, und gleichzeitig sperrt Thread 1 mutex1. Jetzt will jeder das Mutex, das der andere hält, und beide warten für immer.

Die Analyse erkennt das über einen Lock-Graphen. Die Knoten sind die Mutexes. Eine Kante von a nach b bedeutet: Ein Thread fordert b an, während er a möglicherweise hält. Thread 1 erzeugt also die Kante mutex1 nach mutex2, Main die Kante mutex2 nach mutex1. Damit haben wir einen Zyklus, und jeder Zyklus ist ein Deadlock-Kandidat.

### 3. Aufbau des Analyse-Tools · [1:50]

Wie kommt das Tool vom C-Code zu diesem Graphen? Die Analyse ist als Pipeline aufgebaut. Zuerst wird das Programm vorverarbeitet und in einen interprozeduralen Kontrollflussautomaten übersetzt, kurz ICFA. Dann folgt eine billige Dependency Analysis und danach die Pointer-Analyse. Auf deren Ergebnis bauen zwei Lockset-Analysen auf, May und Must. Aus dem May-Lockset entsteht der Lock-Graph, in dem nach Zyklen gesucht wird. Jeden gefundenen Zyklus prüft anschließend der Non-Concurrency-Check mit Hilfe des Must-Locksets und des Kontrollflusses. Was diesen Check übersteht, wird als potenzieller Deadlock gemeldet.

### 4.1 / 4.2 Kontrollfluss und ICFA · [2:30]

Das Fundament von allem ist der Kontrollfluss. Die Frage „Welche Locks hält ein Thread an dieser Stelle?“ hängt nämlich davon ab, über welchen Pfad man dorthin kommt. Der Kontrollfluss wird deshalb dreimal gebraucht: für die Locksets, für die Zuordnung zu Threads und Aufrufkontexten und für den Non-Concurrency-Check.

In der Vorverarbeitung werden Aufrufe über Funktionszeiger in Fallunterscheidungen aufgelöst, und jede Funktion bekommt genau einen Ausgang. So entsteht ein statischer, vollständig bekannter Graph, die ICFA. Ihre Knoten sind Programmpositionen, ihre Kanten sind Operationen wie lock, unlock oder Zuweisungen. Dazu kommen Kanten für Funktionsaufrufe, für Thread-Start, Thread-Ende und Join. Lock, unlock, create und join gelten als primitive Operationen, die glibc selbst wird nicht analysiert.

### 4.3 Dependency Analysis · [3:15]

Der teuerste Schritt ist die Pointer-Analyse. Deshalb läuft vorher die Dependency Analysis als Vorfilter. Sie startet bei den Argumenten von lock und unlock und bei den Thread-IDs von create und join. Dann sammelt sie transitiv alle Zuweisungen, die einen gemeinsamen Variablennamen haben, bis sich nichts mehr ändert. Im Beispiel kommt man so von p über q zu a. Die Variable x und die Funktion log_stats spielen keine Rolle und werden übersprungen.

Das ist grob, aber sound: Damit ein Pointer auf ein Mutex zeigen kann, muss die Adresse über eine Kette von Zuweisungen weitergereicht worden sein, und benachbarte Glieder dieser Kette teilen immer einen Namen. Laut Paper bleiben im Mittel nur 40 Prozent der Zuweisungen relevant, und die Pointer-Analyse wird dadurch um 60 Prozent schneller.

### 4.4 Pointer-Analyse · [4:05]

Die Pointer-Analyse beantwortet die Frage: Auf welche Mutex-Objekte kann ein Lock-Ausdruck zeigen? Das Ergebnis ist eine Menge von Objekten, oder ein Stern für „irgendein Lock“, wenn sich das nicht bestimmen lässt.

Im Paper ist diese Analyse flow-insensitiv, das heißt, jede Zuweisung gilt überall. Das klingt ungenau, ist bei Nebenläufigkeit aber sinnvoll, denn ein anderer Thread kann einen Pointer jederzeit umbiegen. So sind alle Interleavings automatisch abgedeckt. Der Preis ist die Präzision: Im Beispiel zeigt ptr scheinbar immer auf m1 und m2. Bei Locks in Heap-Strukturen landet man schnell beim Stern, und dann entstehen Kanten zu allen Locks. Laut Paper braucht die Pointer-Analyse 93 Prozent der Laufzeit und ist gleichzeitig die Hauptursache für Fehlalarme.

### 4.5 May- und Must-Lockset · [4:55]

Jetzt zum Kern, den Locksets. Sie werden flow-sensitiv entlang des Kontrollflusses berechnet: lock fügt ein Mutex hinzu, unlock entfernt es wieder. Spannend wird es an Merge-Punkten. Im Beispiel wird a nur gesperrt, wenn c gilt. Bei lock(b) ist a also vielleicht gehalten, vielleicht auch nicht.

Das May-Lockset bildet die Vereinigung beider Pfade, hier also {a}. Daraus entstehen die Kanten im Lock-Graphen, denn es darf keine Kante fehlen. Das Must-Lockset bildet den Schnitt, hier die leere Menge. Es wird nur benutzt, um Zyklen zu verwerfen, und verwerfen darf man nur, wenn man sich sicher ist. Großzügig beim Finden und streng beim Verwerfen: So bleibt die Analyse sound.

Und warum geht das flow-sensitiv, ohne Interleavings aufzuzählen? Weil das Lockset eines Threads nur von diesem Thread selbst verändert wird. Jeder Thread kann also einzeln analysiert werden.

### 4.6 Places · [5:45]

Damit das kontextgenau funktioniert, arbeitet die Analyse mit sogenannten Places. Ein Place ist ein Tupel aus den Aufruf- und Create-Stellen und der aktuellen Position. So wird zum Beispiel ein Lock-Wrapper pro Aufrufstelle getrennt betrachtet, und man weiß immer, zu welchem Thread eine Stelle gehört. Jeder Thread startet dabei mit leerem Lockset.

### 4.7 Non-Concurrency-Check · [6:05]

Für jeden Zyklus fragt der Non-Concurrency-Check: Können die beteiligten Stellen überhaupt gleichzeitig laufen? Dafür gibt es zwei Kriterien. Erstens Common Locks: Halten beide Stellen laut Must-Lockset sicher ein gemeinsames Lock, schließen sie sich gegenseitig aus. Zweitens Create und Join: Eine Graphsuche auf der ICFA prüft, ob der passende Join auf allen Pfaden vor der Lock-Stelle liegt. Im Grunde ist das eine Dominator-Frage, wie man sie aus dem Compilerbau kennt.

### 5. Beispiel 1 durch die Pipeline · [6:35]

Für Beispiel 1 heißt das: Die Pointer-Analyse ist trivial, jeder Ausdruck zeigt auf genau ein Mutex. Die Locksets liefern die beiden Kanten mutex1 nach mutex2 und mutex2 nach mutex1. Beim Check ist der Schnitt der Must-Locksets leer, und der Join steht erst hinter den Locks. Der Zyklus bleibt also bestehen. Genau das meldet das Tool: ein Zyklus, ein Check, ein potenzieller Deadlock. Verschiebt man nur den Join vor die Locks, wird der Zyklus verworfen, und das Tool meldet null Deadlocks.

### 6. Soundness · [7:05]

Was garantiert die Analyse? Sound heißt: Jeder echte Deadlock wird gemeldet, es gibt keine False Negatives. Präzise hieße: Jede Meldung ist ein echter Deadlock. Beides zusammen geht nicht, weil Deadlock-Freiheit unentscheidbar ist. Das Paper wählt Soundness und nimmt Fehlalarme in Kauf. Der eigentliche Wert liegt darin: Meldet das Tool nichts, ist das ein Beweis für Deadlock-Freiheit. Allerdings nur relativ zum Modell, also für Programme ohne Undefined Behaviour und für Deadlocks, die aus Zyklen von Mutexes bestehen. Die nächsten zwei Beispiele zeigen genau diese Grenzen.

### 7. Beispiel 2: False Negative · [7:45]

In Beispiel 2 sperrt Main m2 und wartet dann per join auf Thread 2. Thread 2 will m1, das aber Thread 1 hält, und Thread 1 wartet auf m2, das Main hält. Das ist ein echter Deadlock, das Tool meldet aber null Zyklen.

Der Grund: Der Zyklus läuft über einen Thread. Main wartet nicht auf ein Mutex, sondern auf Thread 2, und join ist keine Lock-Operation. Im Lock-Graphen gibt es nur die Kante m1 nach m2. Formal ist die Analyse damit nicht unsound, denn dieser Fall liegt außerhalb ihres Modells. Für die Praxis heißt „kein Deadlock gemeldet“ aber nur „kein Mutex-Deadlock“. Eine mögliche Abhilfe wäre, join als Pseudo-Lock auf den Thread zu modellieren.

### 8. Beispiel 3: False Positive · [8:30]

Beispiel 3 ist der umgekehrte Fall. Thread 1 sperrt m1, m2 und m3, Thread 2 sperrt m3 und m2. Das ergibt einen Zyklus zwischen m2 und m3. Trotzdem gibt es keinen echten Deadlock: Main hält m1, solange Thread 2 läuft, und Thread 1 kommt ohne m1 nicht bis zu m2. Die beiden kritischen Abschnitte können also nie gleichzeitig laufen.

Der Check erkennt das nicht. Die Common Locks greifen nicht, weil Main das Schutzlock stellvertretend für Thread 2 hält und nicht Thread 2 selbst. Und der Create-Join-Check sieht nur den Kontrollfluss, die Ordnung entsteht hier aber über das Mutex. Ergebnis: ein False Positive.

### 9. Fazit · [9:10]

Beide Grenzen haben dieselbe Ursache, nämlich die thread-lokale Sicht. Sie ist zugleich die Stärke der Analyse, weil keine Interleavings aufgezählt werden müssen und das Verfahren dadurch skaliert. Im Paper wurden 715 Debian-Programme untersucht: 262 davon wurden als deadlockfrei bewiesen, 105 hatten vermutlich falsche Alarme, und knapp die Hälfte lief in ein Zeit- oder Speicherlimit. Alle acht künstlich eingebauten Deadlocks wurden gefunden.

Mein Fazit: Das ist der erste sound statische Deadlock-Analysator für realen C-Code. „Sound“ heißt hier aber nur, dass keine Mutex-Zyklen übersehen werden. Und als Lesson Learned: Der Branch wird seit 2016 nicht mehr gepflegt, für den Build waren eigene Anpassungen nötig.

Vielen Dank für die Aufmerksamkeit. Ich freue mich auf Ihre Fragen.

**[~10:00]**
