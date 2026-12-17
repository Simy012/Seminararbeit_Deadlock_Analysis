# Demo-Varianten

Kleine Abwandlungen der Beispiele aus der [Präsentations-README](../README_Praesentation.md), jeweils um **einen** Effekt zu zeigen.

> Die Ergebnisse wurden mit dem Branch `rebased-deadlock-analysis` (Commit `abc1c23`) gemessen.

| Datei | Zeigt | Gemessen |
|---|---|---|
| `example_1b_join_vorher.c` | `join` dominiert Lock-Stelle → Zyklus verworfen | cycles 1, checks 1, deadlocks **0** |
| `example_1c_join_korreliert.c` | Pfad-Insensitivität → FP | cycles 1, checks 1, deadlocks **1** |
| `example_3b_gemeinsamer_lock.c` | Common-Lock-Kriterium greift | cycles 4, checks 4, deadlocks **0** |
| `example_4_pointer_fp.c` | Pointer-Ungenauigkeit → FP | Default: cycles 0, deadlocks 0 · mit `--flow-insensitive-value-set-analysis`: cycles **91**, deadlocks **1** |
| `example_5_lock_wrapper.c` | VLC-Lock-Wrapper: Places trennen die Aufrufstellen → präzise | Default und flow-insensitiv: cycles 0, deadlocks **0** |
| `example_5b_wrapper_ohne_kontext.c` | **Simulation** einer kontext-insensitiven Analyse von 5 → FP | Default: deadlocks 0 · mit `--flow-insensitive-value-set-analysis`: cycles 2, deadlocks **1** |

```bash
for f in example_1b_join_vorher example_1c_join_korreliert example_3b_gemeinsamer_lock example_4_pointer_fp example_5_lock_wrapper example_5b_wrapper_ohne_kontext; do
  echo "== $f"
  ~/Studium/Seminar/cbmc/src/goto-cc/goto-cc $f.c -o $f.o
  ~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument $f.o --show-deadlocks | tail -n 5
done
~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument example_4_pointer_fp.o --show-deadlocks --flow-insensitive-value-set-analysis | tail -n 5
~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument example_5b_wrapper_ohne_kontext.o --show-deadlocks --flow-insensitive-value-set-analysis | tail -n 5
# Places sichtbar machen (Abschnitt "Function: vlc_mutex_lock"):
~/Studium/Seminar/cbmc/src/goto-instrument/goto-instrument example_5_lock_wrapper.o --show-may-lock-sets
```
