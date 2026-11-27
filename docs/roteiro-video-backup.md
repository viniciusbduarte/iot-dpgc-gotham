# Roteiro do Vídeo Backup — Apresentação Final (01/12/2026)

**Duração recomendada:** 2 min 30 s a 4 min  
**Objetivo:** Demonstrar na prática todos os critérios avaliados na Apresentação Final, servindo como garantia caso ocorra qualquer imprevisto de rede/Wi-Fi no dia.

---

## Preparação Antes de Gravar

- [ ] Contêineres rodando (`docker compose ps` mostrando `gotham-mosquitto` e `gotham-homeassistant` como `Up`).
- [ ] Ambos os ESP32 (Node A e Node B) ligados na protoboard, conectados ao Wi-Fi e exibindo **Conectado (Online)** no dashboard **Batcaverna**.
- [ ] Limpar notificações antigas no sino de notificações do Home Assistant.
- [ ] Enquadrar a tela do computador (Dashboard **Batcaverna**) junto com a câmera apontada para a bancada (ou gravação picture-in-picture) para que o botão físico e o LED sejam visíveis simultaneamente.

---

## Sequência de Cenas

### Cena 1 — Abertura e Infraestrutura (20 s)
1. Mostrar brevemente o terminal com `docker compose ps` comprovando Mosquitto e Home Assistant rodando em Docker no notebook.
2. Abrir o Dashboard **Batcaverna** em `http://localhost:8123` destacando:
   - Botão principal do Bat-Sinal (em standby).
   - Cartões de conectividade mostrando **Node A — Bat-Button** e **Node B — Bat-Sinal** como **Online** + tempos de `uptime`.

### Cena 2 — Acionamento Físico → Dashboard + Automação 2A (35 s)
1. Pressionar o botão físico no **Node A (Bat-Button)**.
2. Mostrar ao vivo:
   - LED acendendo no **Node B (Bat-Sinal)**.
   - Ícone do Bat-Sinal no Dashboard mudando imediatamente para **Ligado (amarelo/dourado)** e banner atualizando para *BAT-SINAL ATIVO*.
   - Abrir o painel de notificações mostrando a **Notificação Persistente da Automação 2A** (*"ALERTA CRÍTICO DPGC — Bat-Sinal Acionado pelo Comissário Gordon"*).

### Cena 3 — Automação 1: Desligamento Automático de Segurança (35 s)
1. Manter o Bat-Sinal ligado (sem tocar no botão nem no dashboard) aguardando completar **30 segundos**.
2. Mostrar ao vivo:
   - O Home Assistant enviando o comando de desligamento automático.
   - O LED no **Node B** apagando sozinho.
   - A nova **Notificação Persistente da Automação 1** (*"Bat-Sinal Desligado Automaticamente após 30 segundos"*).

### Cena 4 — Comando Virtual (Dashboard → Node B) e Sincronização (30 s)
1. Clicar no botão virtual **Acionar / Desligar Bat-Sinal** no Dashboard para ligar.
2. Mostrar o LED acendendo no **Node B** instantaneamente (e destacar que NÃO dispara falso alerta de botão físico).
3. Clicar novamente no botão virtual (ou pressionar o botão físico uma única vez) para desligar, demonstrando que o estado do Node A está sincronizado.

### Cena 5 — Monitoramento de Saúde (LWT) + Automação 2B (40 s)
1. Desconectar o cabo USB de alimentação de um dos ESP32 (ex.: **Node B — Bat-Sinal**).
2. Aguardar ~20–25 segundos (pode acelerar suavemente o trecho se desejar, mantendo o relógio visível).
3. Mostrar o cartão de conectividade mudando para **Desconectado (Offline)** e a **Notificação Persistente da Automação 2B** alertando a queda do nó.
4. Reconectar o USB do ESP32 e mostrar ele retornando para **Online** automaticamente.

### Cena 6 — Histórico 24h e Encerramento (20 s)
1. Rolar até o gráfico **Histórico de Acionamentos (Últimas 24h)** e o **Registro de Eventos (Logbook)** mostrando todos os testes gravados no SQLite nativo do Home Assistant.
2. Encerrar citando o repositório GitHub com todos os códigos, configurações YAML e documentação.
