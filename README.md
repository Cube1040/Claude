# Message Glow (Geode-Mod für GD 2.2091)

Markiert in allen Levellisten (Recent, Suche, Listen …) den Creator-Namen mit einem pulsierenden Leuchten und einem Brief-Symbol, wenn der Account **Nachrichten von allen** erlaubt.

## So funktioniert's

Für jeden Creator in der Liste fragt der Mod einmal das öffentliche Profil ab (`getGJUserInfo20.php`, dieselbe Abfrage, die das Spiel beim Öffnen eines Profils macht) und liest die Nachrichten-Einstellung aus:

| Wert | Bedeutung | Anzeige |
|---|---|---|
| 0 | Nachrichten von allen | leuchtet (Standard: grün) + ✉ |
| 1 | nur Freunde | optional, eigene Farbe |
| 2 | aus | nichts |

Die Abfragen laufen **nacheinander** mit einstellbarer Pause (Standard 0,6 s), neueste zuerst. Bei Fehlern (z. B. Rate-Limit) wird die Pause automatisch verlängert. Ergebnisse bleiben bis zum Neustart des Spiels im Speicher, eine bereits geprüfte Person wird also nicht nochmal abgefragt.

## Bauen (ohne eigene Entwicklungsumgebung)

1. Auf GitHub ein neues (gern privates) Repository anlegen.
2. Den kompletten Inhalt dieses Ordners hochladen – **inklusive** des Ordners `.github/workflows`.
3. Im Repo auf **Actions** gehen; der Build startet automatisch (sonst „Build Geode Mod“ → *Run workflow*).
4. Nach ein paar Minuten unter dem Lauf das Artefakt **Build Output** herunterladen und entpacken. Darin liegt `local.message-glow.geode`.
5. Die `.geode`-Datei in den Geode-Mods-Ordner legen:
   - **Windows:** im Spiel *Geode → Ordner-Symbol* öffnen, oder `…\Geometry Dash\geode\mods`
   - **Android:** im Spiel *Geode → Ordner-Symbol* bzw. über den Mods-Ordner des Geode-Launchers
6. Spiel neu starten. Einstellungen findest du unter *Geode → Message Glow → Einstellungen*.

## Lokal bauen (optional)

Mit installiertem [Geode SDK + CLI](https://docs.geode-sdk.org/getting-started/):

```
geode build
```

## Hinweise

- Benötigt Geode v6 und GD 2.2091.
- Der Mod-ID-Präfix `local` ist ein Platzhalter – du kannst in `mod.json` `"id"` und `"developer"` auf deinen Namen ändern (z. B. `deinname.message-glow`).
