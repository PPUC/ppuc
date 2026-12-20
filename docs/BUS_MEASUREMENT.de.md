# RS485-Bus-Timing: Messanleitung

**Für Michael.** Eine Frage, drei Messungen. Sollte in einer Sitzung machbar
sein.

Dies ist die deutsche Fassung des Arbeitsteils von
[`BUS_MEASUREMENT.md`](BUS_MEASUREMENT.md). Der elektrische Hintergrund
(ADM3483-Schwellen, Vorspannung, Jumper) steht im Anhang der englischen Fassung
und wird für die Messungen unten **nicht** gebraucht.

---

## Was Runde 1 gezeigt hat

Zwei Boards auf dem Testsetup, stark abgespeckte YAML, 115200 Baud. Ergebnis:
alle ~10 ms ein Frame, saubere Pegel bei 3,54 V, gültiges v2-Framing
(`A5 09 01 25 01 01` decodiert als Sync / SwitchNoChange / nextBoard 1 /
Sequence 0x25 / Epoch 1) — und **keine Spur der 2000 µs**.

Das war richtig gemessen, der Fehler lag in der Anleitung.
`switchReplyDelayUs` ist **standardmäßig 0**, und zwar überall: in der Firmware,
in libppuc und im `ppuc`-Binary. Es ist **kein YAML-Feld**, kann also in keiner
Spiel-YAML stehen — auch nicht in einer vollständigen. Die alte Anleitung
behauptete, der Wert sei "derzeit auf 2000–4000 µs gesetzt", sagte aber nirgends,
dass man ihn setzen muss. Auf einem Testsetup mit Standardwerten gibt es die
"Blockerzeit" also schlicht nicht zu sehen.

Zwei Dinge folgen daraus, beide nützlich:

- **Zwei Boards ganz ohne Umschaltverzögerung laufen stabil.** Das ist eine
  belastbare Eingrenzung. Das Delay ist nicht grundsätzlich nötig — es ist
  etwas an *mehreren* Boards, das es nötig macht.
- Framing, CRC und Sequenzzählung sind auf einem ruhigen Bus in Ordnung. Der
  Verdacht verschiebt sich auf das, was passiert, wenn sich mehrere Boards
  abwechseln.

---

## Die Frage, die diese Runde beantwortet

> **Treiben jemals zwei Boards gleichzeitig den Bus — und wie nahe kommen sie
> daran?**

Sonst nichts. Überlappen sich zwei Treiber, haben wir die Ursache. Überlappen
sie sich auch bei Delay 0 nie, liegt die Ursache woanders und wir hören hier auf
zu suchen.

### Präzisierung: die Fehler traten bei Schalteränderungen auf

Markus erinnert sich, dass die Fehler auftraten, wenn sich **dedizierte
Schalter** geändert haben. Das passt unangenehm gut zum Code — und es ändert,
wie die Aufnahme gemacht werden sollte.

Eine Änderung an einem dedizierten Schalter ist das Einzige auf dem Board, das
einen **Interrupt** auslöst. `Switches::onSwitchChanges` läuft im PIO-IRQ und
geht dabei über bis zu 16 registrierte Schalter. Das RS485-Sendefenster läuft
durchgehend **mit freigegebenen Interrupts** — ein
`save_and_disable_interrupts()` gibt es dort nirgends:

```c
digitalWrite(rs485Pin, HIGH);                    // DE an
delayMicroseconds(RS485_MODE_SWITCH_DELAY);      // 50 µs
hwSerial->write(frame, frameBytes);              // in den UART-FIFO schreiben
delayMicroseconds(FrameWireTimeUs(frameBytes));  // geschätzte Sendezeit + 200 µs
digitalWrite(rs485Pin, LOW);                     // DE aus
```

DE wird also anhand einer **Schätzung** zurückgenommen, nicht anhand einer
Sendebestätigung — `flush()` wird bewusst vermieden, weil es sich im
Antwortpfad Board → Host offenbar aufhängt. Die 200 µs Reserve in
`FrameWireTimeUs()` sind der gesamte Puffer für alles, was nicht modelliert ist.

Feuert der Schalter-ISR nun genau in dem Fenster zwischen dem Ablauf dieser
Wartezeit und der Ausführung von `digitalWrite(rs485Pin, LOW)`, dann **treibt
dieses Board den Bus für die Dauer des ISR weiter** — und zwar genau in dem
Moment, in dem das nächste Board, das den gerade empfangenen Frame ausgewertet
hat, mit dem Senden beginnen will.

**Wie groß dieses Fenster wirklich ist — eine Korrektur.** In einer früheren
Fassung stand hier, dieser Mechanismus erkläre sämtliche Beobachtungen. Ein
genauerer Blick in den Code trägt das nicht, und der Unterschied ist für die
Messung wichtig.

`delayMicroseconds()` ist `sleep_us()` und wartet auf einen absoluten Zeitpunkt.
Ein Interrupt *während* der Wartezeit hat sie also nie verlängert — auch vor
diesem Fix nicht. Das offene Fenster sind nur die wenigen Instruktionen zwischen
dem Ablauf der Wartezeit und dem Schreiben von DE auf LOW. Ein Interrupt muss
also in eine Lücke von deutlich unter einer Mikrosekunde fallen, um zu schaden.

Der unten beschriebene Überhang von 200 µs war dagegen **bedingungslos**: jedes
Board hat die Leitung bei jedem Frame zu lange gehalten, mit oder ohne
Interrupt. Das ist um zwei Größenordnungen der größere Fehler — und der, der
jetzt behoben ist.

Damit bleibt eine echte offene Frage: Wenn der Überhang bedingungslos auftrat,
warum sollten die Fehler dann überhaupt mit Schalteränderungen korrelieren?
Entweder ist der Interrupt der letzte Tropfen auf einen Überhang, der die
Reserve ohnehin schon aufgezehrt hat — oder am Pfad für Schalteränderungen ist
etwas anderes anders, das wir noch nicht gefunden haben.

**Genau deshalb lohnt sich der Vergleich 1a/1b weiter unten.** Er prüft jetzt
eine offene Frage und bestätigt nicht bloß eine schon feststehende Erklärung.

**Das erklärt vermutlich auch, warum Runde 1 sauber aussah.** Eine abgespeckte
YAML auf dem Testsetup bedeutet einen ruhigen Bus — wurde während der Aufnahme
kein Schalter betätigt, ist der ISR nie gelaufen. Bitte kurz prüfen: waren
überhaupt Schalter angeschlossen und wurden sie bedient?

### Ein Fix ist bereits drin, und die Messung kann ihn überprüfen

Die oben genannte Schätzung läuft rund 200 µs ab, *nachdem* der Frame die
Leitung längst verlassen hat — `write()` muss nur bis in den 32 Byte großen
TX-FIFO kommen. Jedes Board hat den Bus also bei jedem Frame 200 µs länger
gehalten als nötig.

Die Firmware gibt den Treiber jetzt frei, sobald der UART meldet, dass das
letzte Bit draußen ist (BUSY-Flag von `uart0`); die alte Schätzung dient nur
noch als Timeout. Zusätzlich werden während der Freigabe selbst die Interrupts
maskiert. Daraus ergibt sich eine Zahl, die sich am Oszilloskop prüfen lässt:

| | DE high, pro Schalter-Antwort |
|---|---|
| vorher | ~1154 µs (955 µs Frame + 200 µs Reserve) |
| nachher | ~955 µs |

**Läuft eine Firmware, die nach dieser Änderung gebaut wurde, sollte DE pro
Antwort rund 200 µs kürzer aktiv sein.** Das ist eine einfache Kontrolle, ob der
neue Stand läuft — und 200 µs pro Board und Zyklus sind zurückgewonnene Buszeit.

Das ist **nicht** auf Hardware getestet. Es compiliert und die Host-Tests laufen
durch, aber bestätigen kann es nur die Messung. Falls die Frames auf CH2 nicht
mehr sauber decodieren: bitte zuerst diese Änderung verdächtigen und Bescheid
geben — dann wird der Treiber zu früh freigegeben.

---

## Vorab: das Delay explizit setzen

Das ist der Schritt, der letztes Mal gefehlt hat. Der Wert muss auf der
Kommandozeile oder in der INI gesetzt werden — er steht nie in der Spiel-YAML:

```
ppuc … --switch-reply-delay-us 2000
```

oder in der INI-Datei:

```
SwitchReplyDelayUs = 2000
```

Ohne eines von beidem ist der Wert **0**. Bitte pro Aufnahme notieren, welcher
Wert aktiv war.

---

## Aufbau

- **Vier oder mehr Boards am Bus.** Das ist die einzige harte Voraussetzung.
  Zwei Boards können eine Kollision zwischen den Umschaltvorgängen
  *verschiedener* Boards nicht zeigen — und genau darum geht es. Playfield oder
  echte Lasten sind nicht nötig, die Boards müssen nur angesprochen werden und
  antworten.
- **Mindestens ein dedizierter Schalter, angeschlossen und konfiguriert, den du
  wiederholt betätigen kannst.** Nach der Präzisierung oben ist das fast so
  wichtig wie die Anzahl der Boards. Ein Mikroschalter, ein Taster oder einfach
  ein Draht, den du von Hand auf Masse legst, reicht völlig — es müssen nur
  echte Flanken an einem Schaltereingang entstehen, und zwar auf dem Board,
  dessen DE du beobachtest.
- Abschluss und Vorspannung so, wie du sie normalerweise betreibst. Du hast
  gesagt, dass das korrekt aufgebaut ist, und ich bitte nicht darum, das erneut
  zu prüfen.
- Bitte notieren, welcher Host verwendet wird: Raspberry-Pi-Breakout oder
  USB-Adapter.

---

## Messpunkte

RP2040-Pins, laut `io-boards/src/main.cpp` und `io-boards/src/PPUC.h`:

| Kanal | Signal | Pin | Auf welchem Board |
|-------|--------|-----|-------------------|
| CH0 | **DE** (Sendefreigabe) | GPIO 2 | Board **A** |
| CH1 | **DE** (Sendefreigabe) | GPIO 2 | Board **B** |
| CH2 | RS485 **RX** | GPIO 1 | eines von beiden — führt den gesamten Busverkehr |
| CH3 | *falls verfügbar:* ein **Schaltereingang** | GPIO 3–18 | Board **A** |
| GND | Masse | — | erforderlich |

CH3 ist optional, macht M1 aber deutlich leichter lesbar: Schalterflanke, der
dadurch ausgelöste ISR und das Zurücknehmen von DE auf Board A liegen dann auf
einem Bild. Stehen nur drei Kanäle zur Verfügung, lieber CH2 weglassen als CH3 —
der Zusammenhang Schalter → DE ist hier wichtiger als der decodierte Verkehr.
Welcher GPIO das ist, hängt vom verwendeten Port ab; auf dem IO_16_8_1 gilt
Port *n* → GPIO *n+2*.

**Die beiden DE-Kanäle sind die eigentliche Messung.** Letztes Mal war die
Aufnahme eine einkanalige UART-Messung. Die zeigt den Ablauf sehr schön, kann
aber nicht zeigen, ob sich zwei Treiber in die Quere kommen. DE zeigt exakt,
wann welches Board den Bus treibt.

Bitte zwei Boards wählen, die in der **Abfragereihenfolge benachbart** sind —
dort findet die Übergabe statt. Falls die Reihenfolge nicht offensichtlich ist,
sind Board 1 und Board 2 in Ordnung.

**Wie das DE-Signal aussehen sollte**, damit ein fester Versatz nicht als Fehler
gelesen wird: Die Firmware wartet nach dem Setzen von DE fest **50 µs**
(`RS485_MODE_SWITCH_DELAY`), bevor das erste Bit rausgeht — und ebenso rund um
das Zurücknehmen. Erwartet wird also: DE geht auf HIGH, ~50 µs Ruhe auf der
Leitung, dann Daten. Das konfigurierte `switchReplyDelayUs` liegt *vor* der
steigenden DE-Flanke, nicht danach.

---

## M1 — DE-Überlappung (die Hauptmessung)

Auf die **fallende Flanke von CH0** triggern (Board A gibt den Bus frei) und bis
über das Setzen von DE auf Board B hinaus aufzeichnen.

Für mehrere Übergaben notieren:

- **Abstand**: Zeit von der fallenden DE-Flanke auf Board A bis zur steigenden
  DE-Flanke auf Board B.
- **Überlappung**: Wird dieser Abstand jemals negativ — sind also beide
  DE-Leitungen gleichzeitig HIGH, und sei es nur kurz?
- Ob der darauf folgende Frame auf CH2 sauber decodiert.

**Bitte zweimal durchführen — der Unterschied zwischen beiden Durchläufen ist
das eigentliche Experiment:**

| Durchlauf | Bedingung |
|-----------|-----------|
| **1a — ruhig** | Kein Schalter wird betätigt. Sollte Runde 1 reproduzieren: sauber, keine Überlappung. |
| **1b — aktiv** | Der dedizierte Schalter wird während der gesamten Aufnahme dauernd betätigt. |

Bricht der Abstand nur in 1b ein oder wird negativ, ist die Interrupt-Hypothese
bestätigt und wir wissen, was zu reparieren ist. Sehen 1a und 1b gleich aus, ist
sie falsch — was genauso wertvoll ist.

Beides jeweils mit `--switch-reply-delay-us 2000` und mit `0`. Das Delay sollte
den Effekt verdecken, deshalb ist **1b bei Delay 0 der Durchlauf, der ihn am
ehesten zeigt** — bei knapper Zeit dort anfangen.

**Jede Überlappung, egal wie kurz, ist bereits die Antwort.** Ein einziger
Abtastpunkt mit beiden DE-Leitungen HIGH genügt — sie muss nicht weiter
charakterisiert werden.

Den Schalter von Hand in unregelmäßigem Takt zu betätigen ist völlig in Ordnung
und vermutlich sogar besser als ein regelmäßiger Takt: der ISR muss in ein
Fenster von einigen hundert Mikrosekunden fallen, das ist eher eine Frage der
Anzahl der Versuche als der genauen Zeitpunkte. Einfach über die Dauer der
Aufnahme stetig weiterbetätigen.

## M2 — Delay-Messreihe

Gleicher Aufbau mit vier Boards, DE-Kanäle bleiben angeschlossen. Für jeden
Wert:

```
4000, 2000, 1000, 500, 200, 0
```

Jeweils ein paar Minuten laufen lassen und notieren: Verhält sich die Maschine
normal, gehen Schaltermeldungen verloren, und wie groß ist der kleinste
beobachtete DE-zu-DE-Abstand?

Gesucht ist der **kleinste Wert, der noch zuverlässig läuft**. Er bestimmt,
wie viel des Zyklus mit Warten statt mit Arbeit verbracht wird.

## M3 — Wo es bricht

Falls M2 einen Wert findet, bei dem es Probleme gibt: bitte einen Fehlerfall
aufzeichnen — CH2 rund um den Moment, in dem eine Schaltermeldung ausbleibt oder
verfälscht ankommt, zusammen mit beiden DE-Kanälen.

Eine gute Aufnahme des Fehlerfalls ist mehr wert als viele Aufnahmen des
Normalbetriebs.

---

## M4 — Ausgabe-Takt auf Dirty Harry (`OutputFrameFixedRate`)

Getrennt von M1–M3, an Dirty Harrys eigenem Automaten mit seinen fünf Boards.
libppuc kann Ausgabe-Frames jetzt auf zwei Arten takten (docs/STACK.md,
*Output frame pacing*):

- **aus** (die Voreinstellung, so lief bisher jeder Automat): der Host wartet
  nach jeder Schalterkette das ganze `OutputFrameIntervalMs` (4 ms). Ein
  Zyklus ist 4 ms + Ausgabe-Frame (~0,9 ms) + Kette (~2,6 ms): etwa **7,5 ms,
  ~130 Ausgabe-Frames je Sekunde**, und vor jedem Ausgabe-Frame ist die Leitung
  ~4 ms still.
- **an**: ein Frame **alle 4 ms**, die Kette darin, und nach der Kette
  mindestens `OutputFrameMinGapUs` (500 µs) Ruhe. Etwa 250 Frames je Sekunde,
  die Leitung zu ~75 % belegt.

Der Board-Simulator zeigt beides (aus 112–130/s, an 243/s, keine Kollisionen,
nach jeder Kette ≥ 517 µs Ruhe). Was er nicht zeigen kann, ist das Umschalten
des echten Host-Adapters und der ADM3483 bei nur ~0,5 ms Ruhe. Das ist diese
Messung.

**Aufbau.** Der Automat wie er spielt, Pi oder USB-Adapter wie üblich, das
`SwitchReplyDelayUs`, mit dem er sonst läuft (notieren). Tastköpfe:

| Kanal | Signal | Wo |
|---|---|---|
| CH0 | DE, GPIO 2 | das **letzte** Board der Kette. Dirty Harry fragt 5 (Opto, `firstInChain`), 1, 2, 3, 4 ab, also Board **4** |
| CH1 | DE, GPIO 2 | Board **5**, das zuerst antwortet |
| CH2 | RS485 RX, GPIO 1 | irgendein Board: der ganze Verkehr. Als UART 250000 8N1 dekodieren |
| CH3 | Host DE/RE | nur wenn der Adapter es herausführt; sonst die Host-Frames auf CH2 ablesen |

Ein Ausgabe-Frame beginnt mit `A5`, dann ein Byte, dessen unteres Nibble 1 ist
(`01`, oder `11` mit dem Keyframe-Flag): Typ OutputState. Antworten der Boards
haben dort 2 (Schalter) oder 9 (keine Änderung).

**Durchläufe**, je 5 Minuten, erst Attract-Modus, dann ein Spiel mit Flippern
und etwas Bewegung auf dem Spielfeld:

| Lauf | Wie |
|---|---|
| **4a — aus** | wie immer: keine Option, oder `OutputFrameFixedRate = false` |
| **4b — an** | `--output-frame-fixed-rate`, oder `OutputFrameFixedRate = true` in `[Runtime]` |
| **4c — an, Lücke 200** | 4b plus `--output-frame-min-gap-us 200`: wie viel Reserve ist da? |
| **4d — an, Lücke 1000** | nur wenn 4b etwas Falsches zeigt |

**In jedem Lauf messen:**

- **Periode der Ausgabe-Frames**: Beginn eines Ausgabe-Frames bis zum nächsten.
  Erwartet ~7,5 ms (4a), 4,0 ms (4b–4d). Kleinsten und größten Wert notieren.
- **Ruhe nach der Kette**: fallende Flanke von DE an Board 4 (CH0) bis zum
  Beginn des nächsten Host-Frames auf CH2. Erwartet ~4 ms (4a) und 0,5 ms
  oder mehr (4b; 0,2 ms oder mehr in 4c). Alles unter der eingestellten
  Lücke ist ein Fehler: bitte melden.
- **Überlappung**: ein Host-Frame beginnt, während DE an Board 4 noch high ist,
  oder ein verstümmelter Frame auf CH2.
- **Beim Beenden** gibt ppuc-pinmame `PPUC: bus health: … chains, … clean, …
  missed, … session resync(s)` aus. Diese Zeile für jeden Lauf kopieren.
  Verpasste Ketten oder Resyncs in 4b, die 4a nicht hat, heißen „nicht auf
  diesem Automaten“.
- **Mit dem Auge**: die Lampen-Animation im Attract-Modus (das Symptom, das die
  heutigen Timeouts nötig gemacht hat), und ob sich Flipper, Slings und Pops
  gleich anfühlen.

**Pro Lauf notieren:** Lauf, Host-Adapter, `SwitchReplyDelayUs`, Periode
kleinste / typische / größte, kleinste Ruhe nach der Kette, Überlappung ja/nein,
die Bus-Health-Zeile, wie die Animation aussah.

**Was das klärt.** Ist 4b so sauber wie 4a, kann der feste Takt für Dirty Harry
an. Das verdoppelt die Ausgaberate und halbiert die Schalter-Latenz. Ist auch
4c sauber, haben 500 µs Reserve. Benimmt sich 4b schlecht, bleibt der Schlüssel
aus, und die Aufnahme der ersten schlechten Kette sagt warum.

---

## Was pro Durchlauf zu notieren ist

Kurz genügt — eine Zeile pro Durchlauf plus Screenshots:

| Feld | Beispiel |
|------|----------|
| Boards am Bus | 4 |
| `switchReplyDelayUs` | 2000 |
| Schalter wird betätigt? | ja, dauernd / nein |
| Host | Pi-Breakout / USB-Adapter |
| Kleinster DE-zu-DE-Abstand | 82 µs |
| Überlappung beobachtet | nein |
| Verhalten | 5 min stabil / Schalter fielen aus |

---

## Was das klärt

- Ob die Kollision beim Umschalten zwischen Boards die Ursache der Instabilität
  bei mehreren Boards ist — oder ob es etwas anderes ist.
- Auf welchen Wert das Delay gefahrlos reduziert werden kann. Das ist
  Durchsatz, den wir zurückbekommen.

Zeigt M1 bei keinem Delay-Wert eine Überlappung, ist die Umschalt-Hypothese
erledigt. Die nächsten Verdächtigen wären dann der Störabstand der
Ruhepegel-Vorspannung am Empfänger (siehe Anhang der englischen Fassung) und die
Behandlung des Antwortfensters in der Firmware. So oder so wissen wir dann mehr.

---

## Noch eine Anmerkung zur Baudrate

Der Bus läuft mit 115200 (`kBaudRate` in `PPUCProtocolV2.h`), also bei rund 46 %
der 250 kbps, die der ADM3483 maximal kann. Da ist echter Spielraum — aber
**bitte für diese Messungen nicht verändern**. Eine andere Baudrate würde genau
den Vergleich verfälschen, auf den es hier ankommt. Das ist eine eigene Frage
für später, wenn die Stabilität geklärt ist.
