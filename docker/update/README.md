# Update-Server

Statische Dateien über HTTPS. Das Gerät meldet sich nicht an und schickt nur GET-Abrufe. nginx läuft dauerhaft. Signiert wird mit einem zweiten Container, der danach wieder verschwindet und den privaten Schlüssel nicht ins Image nimmt.

## Pfade im Container

Diese Pfade sind fest. Die Compose-Datei mappt die Dateien vom Host darauf.

| Im Container | Inhalt |
|---|---|
| `/hanimandl` | Firmware-Ordner. Seine Struktur ist die URL unter `/hanimandl/`. |
| `/certs/server.crt` | Serverzertifikat (Blatt) |
| `/certs/server.key` | privater Schlüssel des Serverzertifikats |
| `/certs/intermediate.crt` | Intermediate, bei uns die Hanimandl HTTP CA |

Beim Start hängt der Webserver Blatt und Intermediate zu der Kette zusammen, die er ausliefert. Die Root gehört nicht in den Container. Sie liegt im Gerät.

Der URL-Präfix ist der Mount-Punkt `/hanimandl`. Ein anderer Präfix bedeutet, diesen Mount und die `location` in `nginx.conf` gemeinsam zu ändern. Das Gerät speichert eine abweichende Basisadresse später unter Update, Erweitert.

## Ordner auf dem Host

```text
firmware/
  status
  wt32-sc01/
    manifest.json
    manifest.json.sig
    hanimandl-wt32-sc01-12.bin
```

`firmware/` und `certs/` bleiben lokal. Schlüssel, Zertifikate und veröffentlichte Images gehören nicht ins Git.

## Gerätetypen

Die Kennung steht fest im Programm des jeweiligen Geräts und ist gleichzeitig der Ordnername und das Feld `device` in der Versionsdatei. Weicht eines davon ab, nimmt das Gerät die Fassung nicht an.

| Kennung | Gerät |
|---|---|
| `wt32-sc01` | WT32-SC01, ESP32-D0WD, die Fassung in `wt32/` |

Weitere Typen bekommen einen eigenen Ordner mit derselben Kennung. Die Kennung ist am Gerät nicht editierbar.

## Abrufe

Basisadresse, solange sie nicht am Gerät geändert wurde:

`https://192.168.1.238/hanimandl`

| Abruf | Antwort |
|---|---|
| `GET /hanimandl/status` | Datei `status`, Inhalt `ok`. Daran erkennt das Gerät, dass der Server da ist. |
| `GET /hanimandl/wt32-sc01/manifest.json` | Versionsdatei dieses Typs |
| `GET /hanimandl/wt32-sc01/manifest.json.sig` | Signatur dieser Datei, Byte für Byte |
| `GET /hanimandl/wt32-sc01/<dateiname>` | Firmware. Der Dateiname steht in der Versionsdatei und ist nur ein Name, keine Adresse. |

Verzeichnislisten sind aus. Ein unbekannter Typ liefert 404 und ist damit etwas anderes als ein fehlender Server. Antworten tragen `Cache-Control: no-store`.

Es gibt keinen unverschlüsselten Port. Das Gerät folgt keinen Weiterleitungen.

### Versionsdatei

```json
{
  "device": "wt32-sc01",
  "version": 12,
  "version_name": "1.4.0",
  "file": "hanimandl-wt32-sc01-12.bin",
  "size": 1115040,
  "sha256": "...",
  "message": "Stabilere Waage.",
  "allow_later": true
}
```

`version` ist eine vorzeichenlose 32-Bit-Zahl von 1 bis 4.294.967.295 und zählt pro Gerätetyp in Einserschritten. Das Gerät nimmt die Fassung nur an, wenn die Zahl höher ist als die laufende, der Typ zu ihm passt, die Größe in den Programmplatz passt und die SHA-256-Summe stimmt. `version_name` ist Anzeigetext und wird nicht verglichen. `message` ist der Text im Starthinweis, in den Zeichen des Displays, also ohne Umlaute. `allow_later` entscheidet, ob „Später“ angeboten wird.

Die Signatur gilt für die gespeicherten Bytes der Versionsdatei. Nach dem Signieren darf die Datei nicht neu formatiert werden.

## Signieren und Prüfwerte

Der Webserver nimmt keinen Schlüssel an. Derselbe Signiercontainer liefert zwei Hilfen: Größe und SHA-256 einer Firmwaredatei für die Versionsdatei, und das Signieren der Versionsdatei. Der Schlüssel wird als Pfad übergeben, nicht als Inhalt, damit er nicht in der Shell-Historie oder der Prozessliste steht. Er liegt nur lesbar in diesem einen Lauf und nicht unter `/hanimandl`, sonst würde nginx ihn mit ausliefern.

Schlüssel einmalig erzeugen und den privaten Teil außerhalb des Firmware-Ordners aufbewahren:

```text
docker compose run --rm --entrypoint openssl -v C:\Pfad\keys:/keys signer ecparam -name prime256v1 -genkey -noout -out /keys/sign.key
docker compose run --rm --entrypoint openssl -v C:\Pfad\keys:/keys signer ec -in /keys/sign.key -pubout -out /keys/sign.pub
```

Größe und SHA-256 einer Firmwaredatei (zum Einfügen in `manifest.json`):

```text
docker compose run --rm signer hash --file /hanimandl/wt32-sc01/hanimandl-wt32-sc01-12.bin
```

Ausgabe zum Übernehmen:

```text
"size": 1115040,
"sha256": "…"
```

Eine Versionsdatei signieren:

```text
docker compose run --rm -v C:\Pfad\keys\sign.key:/run/key.pem:ro signer --file /hanimandl/wt32-sc01/manifest.json --key /run/key.pem
```

Dabei entsteht `manifest.json.sig`. Das Verfahren ist ECDSA P-256 über SHA-256, die Signatur ist der DER-Block, den OpenSSL schreibt. Der öffentliche Schlüssel `sign.pub` kommt später ins Programm. Der private Schlüssel kommt nicht in den Containerbau, nicht ins Git und nicht auf das Gerät.

Prüfen auf dem Host, im Ordner der Versionsdatei:

```text
openssl dgst -sha256 -verify sign.pub -signature manifest.json.sig manifest.json
```

## Start

Zertifikate vom Host auf die drei Pfade legen und den Server starten:

```text
docker compose up -d
```

Das Serverzertifikat muss den Namen oder die IP enthalten, die das Gerät in der Basisadresse verwendet. Für das aktuelle Zertifikat sind das `lars-desktop.internal` und `192.168.1.238`.

## Was das Gerät daraus macht

Die Fassung in `wt32/` sucht selbst. Eingebaute Fassung ist `3`, Gerätetyp `wt32-sc01`, Basisadresse `https://192.168.1.238/hanimandl`. Eine andere Basisadresse liegt unter Update, Erweitert, und lässt sich dort auf den eingebauten Wert zurücksetzen. Der öffentliche Signierschlüssel steckt in der Fassung und muss zu dem Schlüssel passen, mit dem `manifest.json` signiert wurde.

1. Beim Start, wenn ein WLAN gespeichert ist, läuft die Suche ein paar Sekunden im Startbild. Ohne WLAN oder ohne erreichbaren Server gibt es keinen Hinweis und keinen Wartebildschirm.
2. Die Uhr kommt per NTP. Ohne gültige Zeit scheitert TLS, weil das Zertifikat erst ab dem 28.11.2026 gilt.
3. `status` muss `ok` sein. Dann Versionsdatei und Signatur. Signatur, Typ und eine höhere `version` müssen passen.
4. Eine angebotene Fassung zeigt den Text aus der Versionsdatei. `allow_later` true lässt "Spaeter" zu, false bleibt auf dem Hinweis, bis das Update gelingt.
5. Die Firmware geht in den inaktiven Slot. Erst Prüfsumme und gültiges Image schalten den Start um. Strom weg währenddessen lässt die bisherige Fassung stehen.
6. Nach dem Neustart gilt die neue Fassung erst, wenn Anzeige, Speicher und geschlossene Klappe durch sind. Sonst startet die vorherige Fassung wieder.
7. Während die Klappe offen ist, beginnt keine Suche und kein Download.
