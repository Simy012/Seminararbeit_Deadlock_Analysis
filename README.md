# Seminararbeit - CProvers Deadlock Analyse Tool



## Einführung
Diese Seminararbeit zeigt praktische Codebeispiele, mit welchen das CProvers Deadlock Analyse Tool an seine Grenzen gebracht wird. Außerdem wird das Prinzip von Locksets an verschiedenen Beispielen erläutert.

Das verwendete Tool ist aus der CProver ([CMBC](https://github.com/diffblue/cbmc)) Umgebung. Es wird der rebased-deadlock-analysis Branch verwendet.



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

