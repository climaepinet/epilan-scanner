# Epilan Scanner

Scanner di rete locale per **D1 mini ESP32** (ESP32-WROOM-32, 4 MB). Si usa dal browser, senza app e senza cloud.

## Cosa fa

- Trova i dispositivi collegati (IP e MAC) in circa 30 secondi, anche quelli che non rispondono al ping.
- Dà un nome a ogni dispositivo. Il nome è legato al MAC e resta salvato anche senza corrente.
- Controlla le porte del dispositivo scelto: le più comuni oppure un intervallo.
- Apre le pagine web trovate. Toccando un IP si apre la porta 80.

## Installazione

Serve [Arduino IDE](https://www.arduino.cc/en/software) oppure Arduino CLI, con il pacchetto **esp32 di Espressif, versione 3.x** (provato con la 3.3.13). Non servono altre librerie.

1. Tra gli URL aggiuntivi del Gestore schede inserisci `https://espressif.github.io/arduino-esp32/package_esp32_index.json` e installa `esp32`.
2. Apri `epilan-scanner/epilan-scanner.ino`.
3. Scegli la scheda **WEMOS D1 MINI ESP32** e la sua porta, poi carica.

Con Arduino CLI (sostituisci `COM3` con la tua porta):

```
arduino-cli compile -b esp32:esp32:d1_mini32 --upload -p COM3 epilan-scanner
```

## Primo avvio

1. Collegati alla rete Wi-Fi **Epilan-Scanner**, password **epinet-scanner**.
2. Apri `http://192.168.4.1` se la pagina non compare da sola.
3. Scegli la tua rete a 2,4 GHz e, se vuoi, una password per lo scanner.
4. Ricollegati al tuo Wi-Fi e apri **http://epinet.local**.

La password predefinita della pagina è **epinet-scanner**. È pubblica: scegline una tua durante la configurazione.

## Da sapere

- Se all'accensione il Wi-Fi non è raggiungibile, la rete Epilan-Scanner ricompare e la scheda riprova ogni 3 minuti. Da lì si cambiano anche rete e password.
- La pagina usa HTTP: la password viaggia in chiaro sulla rete locale. Non esporla su Internet.
- Nelle reti più grandi di /24 controlla solo il blocco di 254 indirizzi in cui si trova la scheda.
- Con una VPN attiva (per esempio Tailscale) che ha una rotta verso la stessa rete, la pagina potrebbe non aprirsi.
- Due schede sulla stessa rete avrebbero lo stesso indirizzo: cambia `HOSTNAME` nel file `.ino`.
- Usalo solo su reti tue o che sei autorizzato a controllare.
## Licenza

Distribuito con licenza [MIT](LICENSE).
