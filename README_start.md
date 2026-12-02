# Seminararbeit - CProvers static Deadlock Analyse Tool



## Einführung

Diese Seminararbeit betrachtet das CProvers static Deadlock Analyse Tool. Anhand verschiedener Beispiele wird gezeigt, wie False positives und False negatives auftreten können.

Außerdem wird das Prinzip von Locksets an verschiedenen Beispielen erläutert.

Das verwendete Tool ist aus der CProver ([CMBC](https://github.com/diffblue/cbmc)) Umgebung. Es wird der rebased-deadlock-analysis Branch verwendet.

Das Setup für die Einrichtung des Tools finden Sie am Ende unter [Setup](#setup)





## Einführungsbeispiel

### Code
```c
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>

pthread_mutex_t mutex1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex2 = PTHREAD_MUTEX_INITIALIZER;


// Thread function that locks mutex1 and then tries to lock mutex2
void* thread1(void* arg) {
    pthread_mutex_lock(&mutex1);
    pthread_mutex_lock(&mutex2);

    pthread_mutex_unlock(&mutex2);
    pthread_mutex_unlock(&mutex1);

    return NULL;
}



int main() {
    pthread_t t1;

    // Create a thread that will lock mutex1 and then try to lock mutex2
    pthread_create(&t1, NULL, thread1, NULL);

    
    // Main thread locks mutex2 and then tries to lock mutex1, leading to a potential deadlock
    pthread_mutex_lock(&mutex2);
    pthread_mutex_lock(&mutex1);

    pthread_mutex_unlock(&mutex1);
    pthread_mutex_unlock(&mutex2);


    // Wait for the thread to finish
    pthread_join(t1, NULL);

    // Clean up mutexes
    pthread_mutex_destroy(&mutex1);
    pthread_mutex_destroy(&mutex2);

    return 0;
}
```

### Tabellarische Darstellung

```
	Main-Thread					Thread1
	    |
	 Create T1					Created
	    |						   |
	    |						aquire(m1)
	aquire(m2)					   |
	    |						   |
				!DeadLock! 

```



## Lockset

Ein Lockset ist die Menge aller Locks, die ein Thread zu einem bestimmten Zeitpunkt gleichzeitig hält.

Beispiel:
```python
Ereignis	Aktion			Lockset danach
1. 			acquire(y)		{y}
2.			acquire(x)		{y, x}
3.			release(x)		{y}
4.			release(y)		{}
``` 


## Lockgraph

Jedes Lock spiegelt einen Knoten in einem Lockgraphen wieder.
Bei jedem acquire eines Locks wird eine Kante aufgebaut von allen vorherigen Locks im Lockset zu dem neu hinzugefügten.
Bsp.: 
```
lockset {x}
acquire(y) 			    | Lockgraph adds x -> y
lockset {x, y}
acquire(z)
lockset {x, y, z}   | Lockgrapg adds x -> z; y -> z
```








## Frage 3 zum Testskript

Hier geht es um folgendes Sample Programm:

```c
#include <pthread.h>

pthread_mutex_t l1 = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t l2 = PTHREAD_MUTEX_INITIALIZER;

void* thread_l1_l2(void*) {
    pthread_mutex_lock(&l1); // acquire l1
    pthread_mutex_lock(&l2); // wants l2 -> potential deadlock here
    pthread_mutex_unlock(&l2);
    pthread_mutex_unlock(&l1);
    return NULL;
}

void* thread_l1(void*) {
    pthread_mutex_lock(&l1); // wants l1 -> potential deadlock here
    pthread_mutex_unlock(&l1);
    return NULL;
}

int main() {
    pthread_t tid1, tid2;
    pthread_create(&tid2, 0, thread_l1_l2, 0);
    pthread_mutex_lock(&l2); // acquire l2
    pthread_t tid3; pthread_create(&tid3, 0, thread_l1, 0);
    pthread_join(tid3, 0); // waits for thread that wants l1
    pthread_mutex_unlock(&l2);
}
```

### Frage
Does the tool flag the potential deadlock, or does it suffer a False Negative because parent-thread locks are invisible inside child execution contexts?

The tool output shows:
```ps
Checking location tags
Sanitization was not necessary
Function Pointer Removal
Removing returns
Pointer Analysis (0.001s)
May Lock Set Analysis (0s)
Must Lock Set Analysis (0s)
*** Statistics
Must-lockset lock case1: 4
Must-lockset lock case2: 0
Construct Lock Graph (0s)
0 lock l1
  owned at {([(_start, (14, file my_deadlock_test.c line 20), function_call), (main, (2, file my_deadlock_test.c line 22 function main), thread_create)], 24), ([(_start, (14, file my_deadlock_test.c line 20), function_call), (main, (5, file my_deadlock_test.c line 24 function main), thread_create)], 19)}
  acquired ([(_start, (14, file my_deadlock_test.c line 20), function_call), (main, (2, file my_deadlock_test.c line 22 function main), thread_create)], 25)
  -> 1
1 lock l2
  owned at {([(_start, (14, file my_deadlock_test.c line 20), function_call)], 3), ([(_start, (14, file my_deadlock_test.c line 20), function_call), (main, (2, file my_deadlock_test.c line 22 function main), thread_create)], 25)}
*** Statistics:
  Number of threads:                3
  Number of threads in loop:        0
  Number of locks:                  2
  Number of lock operations:        4
  Number of indeterminate lock ops: 0
  Size of largest lock set:         2
Check Cycles (0s)
  Number of cycles:                 0
  Number of non-concurrency checks: 0
  Length of longest valid cycle:    0
* potential deadlocks    0
```

We see that it shows 0 potential deadlocks. But the C-Programm implements a potential deadlock.

```
Main-Thread			thread_l1		thread_l1_l2
	|					|				|
acquires(l2)			|				|
	|					|			acquires(l1)
```

Now we run into a deadlock:
- Main-Thread waits for thread_l1 to finish
- thread_l1 waits for lock l1
- thread_l1_l2 waits for lock l2










## Setup

Als Umgebung habe ich mit WSL Ubuntu 22.04 unter Windows installiert.

Ausgeführte Befehle


1. **Tools updaten / installieren**
```ps
sudo apt update
sudo apt install -y build-essential git flex bison cmake curl wget python3
```

2. **Ordner anlegen und Repository klonen**
```ps
mkdir -p ~/Studium/Seminar
cd ~/Studium/Seminar

git clone https://github.com/diffblue/cbmc.git
cd cbmc
```

3. **In den richtigen Branch auschecken**
```ps
git switch rebased-deadlock-analysis
```

4. **Abhängigkeit herunterladen**
```ps 
make minisat2-download
```

5. **Veraltete Makefiles updaten**
Bei Bison 3.8.x kann es zu Fehlern kommen, weil ältere Makefiles .hpp-Header umbenennen, obwohl die generierten C++-Dateien weiterhin .hpp einbinden.
In den folgenden betroffenen Makefiles müssen die Parser-Regeln angepasst werden.
```ps
cd ~/Studium/Seminar/cbmc/src/ansi-c
nano Makefile
```

Ersetzte darin:
```ps
ansi_c_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyansi_c -d parser.y -o $@
	mv ansi_c_y.tab.hpp ansi_c_y.tab.h

ansi_c_y.tab.h: ansi_c_y.tab.cpp
	if [ -e ansi_c_y.tab.hpp ] ; then mv ansi_c_y.tab.hpp ansi_c_y.tab.h ; else \
        mv ansi_c_y.tab.cpp.h ansi_c_y.tab.h ; fi
```

durch:

```ps
ansi_c_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyansi_c -d --defines=ansi_c_y.tab.h parser.y -o $@

ansi_c_y.tab.h: ansi_c_y.tab.cpp
	@test -f ansi_c_y.tab.h
```

Dasselbe muss für 3 weitere Dateien wiederholt werden.

```ps
cd ~/Studium/Seminar/cbmc/src/xmllang
nano Makefile
```

Ersetzte darin:
```ps
xml_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyxml -d parser.y -o $@
	mv xml_y.tab.hpp xml_y.tab.h

xml_y.tab.h: xml_y.tab.cpp
	if [ -e xml_y.tab.hpp ] ; then mv xml_y.tab.hpp xml_y.tab.h ; else \
        mv xml_y.tab.cpp.h xml_y.tab.h ; fi
```

durch:

```ps
xml_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyxml -d --defines=xml_y.tab.h parser.y -o $@

xml_y.tab.h: xml_y.tab.cpp
	@test -f xml_y.tab.h
```

und 

```ps
cd ~/Studium/Seminar/cbmc/src/jsil
nano Makefile
```

Ersetzte darin:
```ps
jsil_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjsil -d parser.y -o $@
	mv jsil_y.tab.hpp jsil_y.tab.h

jsil_y.tab.h: jsil_y.tab.cpp
	if [ -e jsil_y.tab.hpp ] ; then mv jsil_y.tab.hpp jsil_y.tab.h ; else \
        mv jsil_y.tab.cpp.h jsil_y.tab.h ; fi
```

durch:

```ps
jsil_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjsil -d --defines=jsil_y.tab.h parser.y -o $@

jsil_y.tab.h: jsil_y.tab.cpp
	@test -f jsil_y.tab.h
```


und für die letzte Datei

```ps
cd ~/Studium/Seminar/cbmc/src/json
nano Makefile
```

Ersetzte darin:
```ps
json_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjson -d parser.y -o $@
	mv json_y.tab.hpp json_y.tab.h

json_y.tab.h: json_y.tab.cpp
	if [ -e json_y.tab.hpp ] ; then mv json_y.tab.hpp json_y.tab.h ; else \
        mv json_y.tab.cpp.h json_y.tab.h ; fi
```

durch:

```ps
json_y.tab.cpp: parser.y
	$(YACC) $(YFLAGS) $$flags -pyyjson -d --defines=json_y.tab.h parser.y -o $@

json_y.tab.h: json_y.tab.cpp
	@test -f json_y.tab.h
```


6. **CBMC bauen:**
```ps
cd ~/Studium/Seminar/cbmc/src
make -j2
```

7. **Wenn das erfolgreich war goto-cc und goto-instrument testen:**
```ps
./src/goto-cc/goto-cc --help
./src/goto-instrument/goto-instrument --help
```

8. **Testskript kompilieren:**
```ps
~/Studium/Seminar/cbmc/src/goto-cc/goto-cc my_deadlock_test.c -o my_deadlock_test.o
```

9. **Deadlock-Analyse starten:**
```ps
~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument my_deadlock_test.o --show-deadlocks
```

