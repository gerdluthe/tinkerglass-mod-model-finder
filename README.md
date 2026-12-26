# Model Finder (tinkerglass-Mod für die DJI Goggles 3)

Merkt sich die letzte GPS-Position des Modells und zeigt sie als QR-Code fürs Handy.

![Modell-Finder](docs/screenshot.png)

> **Alpha.** Parser, Speicherung, Hook und Anzeige sind auf dem PC getestet, **auf der Brille noch nicht**.

## Voraussetzungen

- DJI Goggles 3, Firmware 01.00.1600, tinkerglass installiert
- Modell mit GPS und Betaflight, Rotorflight oder INAV an einer DJI-Air-Unit
- Im OSD-Layout des Flight Controllers eingeschaltet: **GPS Latitude und GPS Longitude**
  (jedes Format; bei Betaflight und Rotorflight geht auch der Plus Code)

Analogbild geht nicht: Dort ist das OSD Teil des Bildes, kein Text.

## Installieren

1. Unter **Releases** (rechts auf der GitHub-Seite) `tinkerglass-mod.zip` herunterladen. Nicht entpacken.
2. https://tinkerglass.org/app/ in Chrome oder Edge öffnen und die Brille per USB-C verbinden.
3. *More → Developer mode* und *Show and install untrusted mods* einschalten.
4. Unter *Mods → Add or remove mods* die ZIP-Datei wählen. Zuerst **Try** nehmen: Das ist nach einem
   Neustart der Brille wieder weg.

Nutzung auf eigene Gefahr. Änderungen an der Brille können Garantie und DJI-Konto betreffen.

## In English

Saves the model's last GPS position on the DJI Goggles 3 and shows it as a QR code for your phone. Needs
firmware 01.00.1600, a DJI air unit, and latitude and longitude in the Betaflight, Rotorflight or INAV
OSD. Download `tinkerglass-mod.zip` from **Releases**, turn on *Developer mode* and *Show and install
untrusted mods* in the tinkerglass app, then pick the ZIP under *Mods → Add or remove mods*. Set the language
to English in the mod's settings. Alpha: not yet tested on real goggles. Use at your own risk.

## Erster Test (Propeller oder Rotorblätter ab)

1. Modell draußen einschalten und auf den GPS-Fix warten. Die Koordinaten müssen im OSD stehen.
2. Auf der Brille *More → tinkerglass → Home*: Bei Model Finder steht „Tracking“.
3. Modell ausschalten. Nach etwa 2 Sekunden steht dort „Position saved“.
4. *Mods → Model Finder → Open*: QR-Code scannen und den Ort auf der Karte vergleichen.

## Verhalten

- Gespeichert wird bei Bewegung alle 5 Sekunden und 2 Sekunden nach dem Abriss der Verbindung.
- Die letzten zehn Flüge bleiben erhalten, auch nach dem Ausschalten.
- Verliert das GPS vor dem Absturz den Fix, bleibt die letzte gültige Position stehen und wird gelb markiert.
- Einzelne Ausreißer von mehr als 500 m werden ignoriert.
- Einstellungen: Sprache, Kartendienst (Google Maps, Apple Maps, OpenStreetMap, Geo-Link).

## Test auf dem PC

    mkdir -p test/build && gcc -std=gnu11 test/test.c -o test/build/t -lm && test/build/t test/build

## Bauen und veröffentlichen

- Jeder Push auf `main` baut eine Test-ZIP (*Actions* → Lauf → *Artifacts* → `model-finder`).
- Ein Tag `v<Version aus mod.json>` veröffentlicht die ZIP unter *Releases*:
  `git tag v0.1.0 && git push origin v0.1.0`
- Neue Version: erst `version` in `mod.json` erhöhen, dann den passenden Tag setzen.
