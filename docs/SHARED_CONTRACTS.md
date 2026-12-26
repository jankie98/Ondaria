# Contratti tra interfaccia e motore

Punto di partenza per le revisioni. Questo documento non introduce nuove API.

- Conservare gli identificatori di device, parametri, automazioni e preset. Riutilizzare Device, DeviceParameter, ParameterSpec e il modello di Tracktion. Concordare migrazioni e compatibilità prima di cambiare il formato dei progetti.
- Specificare chi possiede gli oggetti, quando scadono i riferimenti e quali thread possono chiamare ogni operazione. Evitare accessi UI, I/O e attese nel callback audio. Separare letture della UI e comandi di modifica.
- Descrivere esplicitamente errori, annullamento, stato mancante, comportamento durante il cambio di progetto e impatto su undo e recovery.
- Per un nuovo parametro concordare ID, unità, intervallo, default, conversioni, formattazione e automazione. Per la diagnostica distinguere latenza dichiarata, misurata, blocchi tardivi e XRUN.

## Proposta da inserire nell'issue

Indicare consumatore e produttore, firma prevista, esempio d'uso, thread, durata, errori, retrocompatibilità e test. Registrare il consenso dei due responsabili e lo SHA della PR. Aggiornare questo documento con la modifica approvata. Fino ad allora restano valide le interfacce già integrate.
