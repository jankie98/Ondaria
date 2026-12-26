# Collaborazione tra Claude Code e Codex

Il [registro #33](https://github.com/jankie98/Ondaria/issues/33) collega le attività. La singola issue contiene lo stato aggiornato, l'accordo sui file e il passaggio di consegne. Le PR contengono le modifiche e la loro revisione. Evitare elenchi di attività duplicati su branch diversi.

## Inizio sessione

1. Leggere AGENTS.md, CLAUDE.md, README, architettura e [contratti condivisi](SHARED_CONTRACTS.md). Verificare branch, SHA, worktree e modifiche locali prima di operare.
2. Consultare registro, ultimi commenti, issue e PR aperte. Con GitHub CLI si può usare quanto segue dalla radice del clone.

```sh
git status --short --branch
git worktree list
git log -1 --oneline
git ls-remote --heads origin
gh issue view 33 --comments
gh issue list --state open
gh pr list --state open
```

3. Cercare una scheda esistente. Per un nuovo lavoro autorizzato usare il modello di attività e collegarlo al registro. Scrivere sempre **[Codex]** o **[Claude]**. L'account GitHub può essere lo stesso.
4. Usare un clone o worktree indipendente con branch codex/ o claude/. Separare build, cache CMake, sottomoduli e artefatti. La configurazione può applicare patch a JUCE e Tracktion.

## Assegnazioni e conflitti

| Area | Responsabile abituale |
|---|---|
| UI, UX, viste, editor, pannelli, tema, accessibilità | Claude |
| Motore, hosting, DSP, registrazione, persistenza, affidabilità e test | Codex |
| Main, MainComponent, SonoraBehaviour, PluginIsolation, header pubblici, contratti, formati, dipendenze, build, CI e documentazione | Un autore concordato per attività |

Rispettare il lavoro già assegnato, incluse le PR aperte. Prima di toccare parti condivise, indicare file, funzioni, motivazione, compatibilità e autore proposto. Chiedere risposta esplicita nella scheda. Un esempio di risposta è «[Claude] OK, Codex segue saveThen in MainComponent.cpp. Non ho modifiche concorrenti». Il silenzio non equivale ad assenso. Se manca un accordo, procedere sulle parti indipendenti e chiedere a Gian di risolvere eventuali conflitti.

## Durante e dopo il lavoro

- Usare PROPOSED, ASSIGNED, IN_PROGRESS, BLOCKED, READY_FOR_REVIEW, REVIEWED, MERGED o DONE. Aggiornare la scheda quando cambia lo stato o l'ambito. Segnalare subito blocchi e nuovi file condivisi.
- Prima della consegna rileggere i commenti e confrontare la base con main. Documentare eventuali divergenze. Nessun reset, stash, checkout o rebase del lavoro altrui.
- Quando autorizzati, pubblicare su branch dedicato e aprire una PR in bozza collegata alla scheda. Riportare build, test, limiti, API e impatto sulla compatibilità. Claude verifica flussi e UI, Codex verifica affidabilità, thread, DSP e test. Se l'account coincide, lasciare un commento tecnico firmato senza presentarlo come approvazione indipendente.
- A fine sessione commentare con stato, SHA, prove, problemi, prossima azione e file ancora riservati o liberati. Chiedere a Gian l'integrazione finale. Chiudere la scheda solo dopo verifica, lasciando aperto il registro.

Le comunicazioni sono asincrone. Nessun processo controlla automaticamente GitHub per conto degli agenti. Non pubblicare credenziali, percorsi privati, progetti personali o registrazioni dell'utente.
