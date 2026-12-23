# TG98 — Telegram for Windows 95, 98 and NT 4.0 PowerPC

**[English](#english) · [Português](#português)**

![TG98 private chat](docs/screenshots/private-chat.png)

---

## English

TG98 is a native Telegram client for Windows 95, 98, ME and NT 4.0, in the style of a 1998 messenger. There is also a build for **Windows NT 4.0 on PowerPC**. The program is about 150 KB (most of it the emoji images), written in C89 against plain Win32 and Winsock 1.1, with no DirectX, no .NET and no extra DLLs.

These systems can't speak MTProto or modern TLS, so a small **gateway** does that part. It runs on any Linux box (a Raspberry Pi works fine), logs in to *your* Telegram account with [Telethon](https://github.com/LonamiWebs/Telethon) and offers TG98 a tiny HTTP/1.0 text protocol on the local network.

```
Windows 98 (TG98.EXE) --HTTP/1.0, cp1252--> gateway.py (Linux) --MTProto--> Telegram
```

### Features

- A regular Windows 98 window: menus, toolbar, contact list, conversation, status bar. It follows the system colors and font, fits a 640×480 screen and looks right in 256 colors
- Conversations read like a messenger log: "Marina says:" in that person's color, the text, and the time on the right, with a line between days
- Contact list with unread counters and a preview of the last message. Type in **Localizar** (Ctrl+F) to filter it; accents don't matter. F6 jumps to the next unread conversation
- The network runs in the background, so the window never freezes while the gateway answers
- Each conversation keeps its own draft, so switching never carries text to the wrong person. If a message can't be sent, the text goes back to the box
- A conversation only counts as read when its window is in front. New messages flash the window, change the tray icon and beep
- Reading older messages is not interrupted when new ones arrive; "Mostrar mensagens anteriores" loads up to 200
- Color emoji: 233 common ones (Twemoji, 16×16), with a picker (Ctrl+E). Picked emoji go out as `:name:` and the gateway turns them back into real emoji
- Photos appear in the conversation (up to 240×180); double-click for a larger view (up to 640×480). The gateway converts them to 8-bit BMP, so no JPEG decoder is needed
- Works from the keyboard: Tab, arrows, Enter to send, Shift+Enter for a new line, Esc to close the conversation. Right-click a message to copy it
- The window position, the list width and the options are remembered. The gateway address and key are set in **Arquivo > Configurar conexão**

The interface is in Portuguese.

### Screenshots

| Start | Group chat |
|---|---|
| ![Start](docs/screenshots/start.png) | ![Group chat](docs/screenshots/group-chat.png) |

| Emoji picker | Double-click: larger photo |
|---|---|
| ![Emoji picker](docs/screenshots/emoji-picker.png) | ![Photo viewer](docs/screenshots/photo-viewer.png) |

| Connection settings | Windows NT 4.0 on PowerPC |
|---|---|
| ![Connection settings](docs/screenshots/config.png) | ![TG98 on Windows NT 4.0 PowerPC](docs/screenshots/nt-powerpc.png) |

| About |
|---|
| ![About](docs/screenshots/about.png) |

These screenshots come from Windows 95 and Windows NT 4.0 PowerPC running in emulators, with a test gateway. The conversations and the photo in them are made up.

### Setup

**1. Gateway (Linux, Python 3.9+)**

```sh
mkdir ~/tg98 && cp gateway/* ~/tg98/ && cd ~/tg98
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
cp tg98.env.example tg98.env && chmod 600 tg98.env
# edit tg98.env: API_ID / API_HASH from https://my.telegram.org, and a long random KEY
.venv/bin/python login.py          # phone number, code, 2FA password (once)
sudo cp tg98.service /etc/systemd/system/ && sudo systemctl enable --now tg98
```

The gateway listens on port 9870 and every request must carry the key. Keep it on your LAN only. `firewall.nft` is an example that allows only the Windows 98 machine.

**2. Windows**

Download from [Releases](../../releases): `TG98-2.0.1.zip` for Windows 95, 98 and ME, or `TG98-2.0.1-NT4-PowerPC.zip` for Windows NT 4.0 on PowerPC. Put the files in a folder and open `TG98.EXE`: the first time, it asks for the gateway's address, the port and the key (the same KEY) and saves them in `TG98.INI`. A `TG98.INI` from version 1.x works as it is, and so does the 1.3 gateway.

### Building

- **On Windows 98:** `BUILD.BAT` (Dev-C++ 4.9.9.2 / GCC 3.4) or `BUILDOW.BAT` (Open Watcom 1.9).
- **On Linux or macOS:** `WATCOM=/path/to/open-watcom-v2 client/build.sh`
- **For Windows NT 4.0 PowerPC:** `WATCOM=/path/to/open-watcom-v2 client/ntppc/build.sh` (needs Docker and Python 3). GCC compiles the same `TG98.C`, and `elf2pe.py` turns the result into a Windows program: `client/ntppc/build/TG98.EXE`

Uppercase `.C` is treated as C++ by both GCC and Watcom, so the scripts force C with `-x c` and `-cc`.

The emoji list is `gateway/emoji.txt`; its line order is the emoji number, so only add new ones at the end. After changing it, run `python3 client/mkemoji.py /folder/with/twemoji/72x72` (Pillow needed) to rebuild `EMOJI.BMP`, `EMOJIM.BMP` and `EMOJI.H`, and copy the new `emoji.txt` next to `gateway.py`. The icon and the toolbar pictures are drawn by `python3 client/mkart.py`.

Tested on Windows 95 (640×480 in 256 colors and 800×600) and on Windows NT 4.0 PowerPC (1024×768), both in emulators. Not yet tested: Windows 98 and ME for version 2.0, NT 4.0 on Intel, a real PowerPC machine, and the two `.BAT` builds.

### Protocol

Plain text in Windows-1252, one item per line, fields separated by TAB. The first line is `OK...` or `ERRO<TAB>reason`, and line breaks inside a message are sent as `0x1F`.

| Request | Response lines |
|---|---|
| `GET /ping?k=KEY` | `OK  name  seq` |
| `GET /dialogs?k=KEY&n=40` | `id  unread  muted  title  time  preview` |
| `GET /messages?k=KEY&chat=ID&n=40&read=1` | `msg_id  time  outgoing  sender  text` |
| `POST /send?k=KEY&chat=ID` (body = text) | `OK  msg_id` |
| `GET /poll?k=KEY&since=SEQ&wait=25` | `OK  seq`, then `seq  chat_id  outgoing  muted  title  sender  text` |
| `GET /photo?k=KEY&chat=ID&msg=ID[&big=1]` | the message's photo as an 8-bit BMP, up to 240×180 (640×480 with `big=1`) |

With `&p=1` in `/messages` (TG98 1.3 sends it), a photo message gets a sixth field, `WxH`, which is the size `/photo` will return, and its text is only the caption. Without it, photos still arrive as `[foto] caption`. The gateway downloads the smallest Telegram size that covers the box and keeps the BMPs in `gateway/fotos/` (the newest 400).

With `&e=1` (TG98 1.2 sends it), each emoji listed in `emoji.txt` arrives as `0x1E` plus two characters, `'0' + n / 64` and `'0' + n % 64`, where `n` is its line in the file. Without it, emoji become text, so TG98 1.0 and 1.1 keep working. In `/send`, `:name:` becomes the emoji.

### Privacy and security

The gateway holds a full login session for your Telegram account (`tg98.session`), so protect that file the way you would a password. Traffic between Windows 98 and the gateway is unencrypted HTTP; use it only on a network you trust.

TG98 is not affiliated with Telegram.

### Credits

Emoji images: [Twemoji](https://github.com/jdecked/twemoji) by Twitter, Inc. and other contributors, licensed under [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/). They were scaled down to 16×16 for `client/EMOJI.BMP`.

---

## Português

O TG98 é um cliente nativo do Telegram para Windows 95, 98, ME e NT 4.0, no estilo de um mensageiro de 1998. Há também uma versão para **Windows NT 4.0 em PowerPC**. O programa tem uns 150 KB (a maior parte são as imagens dos emojis), em C89 com Win32 puro e Winsock 1.1, sem DirectX, sem .NET e sem DLL extra.

O Windows 98 não fala MTProto nem TLS moderno, então uma pequena **ponte** (gateway) faz essa parte. Ela roda em qualquer Linux (um Raspberry Pi serve), entra na *sua* conta do Telegram com o [Telethon](https://github.com/LonamiWebs/Telethon) e oferece ao TG98 um protocolo HTTP/1.0 de texto na rede local.

```
Windows 98 (TG98.EXE) --HTTP/1.0, cp1252--> gateway.py (Linux) --MTProto--> Telegram
```

### Recursos

- Janela comum do Windows 98: menus, barra de ferramentas, lista de conversas, conversa e barra de status. Segue as cores e a fonte do sistema, cabe em 640×480 e fica certa em 256 cores
- A conversa se lê como num mensageiro: "Marina diz:" na cor de cada pessoa, o texto e a hora à direita, com uma linha entre os dias
- Lista com o número de não lidas e a prévia da última mensagem. Digite em **Localizar** (Ctrl+F) para filtrar, com ou sem acento. F6 vai para a próxima não lida
- A rede roda em segundo plano: a janela não trava enquanto a ponte responde
- Cada conversa tem o seu rascunho: trocar de conversa não leva o texto para outra pessoa. Se o envio falha, o texto volta para a caixa
- A conversa só conta como lida com a janela na frente. Mensagem nova pisca a janela, troca o ícone perto do relógio e toca um aviso
- Quem lê mensagens antigas não é puxado para o fim quando chega uma nova; "Mostrar mensagens anteriores" busca até 200
- Emojis coloridos: 233 dos mais comuns (Twemoji, 16×16), com tabela para escolher (Ctrl+E). O emoji escolhido sai como `:nome:` e a ponte o transforma em emoji de verdade
- Fotos dentro da conversa (até 240×180); dois cliques abrem maior (até 640×480). A ponte converte para BMP de 8 bits, então não precisa de decodificador de JPEG
- Funciona pelo teclado: Tab, setas, Enter envia, Shift+Enter muda de linha, Esc fecha a conversa. O botão direito copia a mensagem
- Guarda a posição da janela, a largura da lista e as opções. O endereço e a chave da ponte ficam em **Arquivo > Configurar conexão**

### Imagens

| Início | Conversa em grupo |
|---|---|
| ![Início](docs/screenshots/start.png) | ![Conversa em grupo](docs/screenshots/group-chat.png) |

| Tabela de emojis | Dois cliques: foto maior |
|---|---|
| ![Tabela de emojis](docs/screenshots/emoji-picker.png) | ![Foto maior](docs/screenshots/photo-viewer.png) |

| Configurar a conexão | Windows NT 4.0 em PowerPC |
|---|---|
| ![Configurar conexão](docs/screenshots/config.png) | ![TG98 no Windows NT 4.0 PowerPC](docs/screenshots/nt-powerpc.png) |

| Sobre |
|---|
| ![Sobre](docs/screenshots/about.png) |

As telas são do Windows 95 e do Windows NT 4.0 PowerPC em emuladores, com uma ponte de teste. As conversas e a foto são inventadas.

### Instalação

**1. Ponte (Linux, Python 3.9+)**

```sh
mkdir ~/tg98 && cp gateway/* ~/tg98/ && cd ~/tg98
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
cp tg98.env.example tg98.env && chmod 600 tg98.env
# edite o tg98.env: API_ID / API_HASH de https://my.telegram.org e uma KEY longa e aleatória
.venv/bin/python login.py          # telefone, código, senha de 2 etapas (uma vez)
sudo cp tg98.service /etc/systemd/system/ && sudo systemctl enable --now tg98
```

A ponte escuta na porta 9870 e todo pedido precisa da chave. Deixe-a só na rede local. O `firewall.nft` é um exemplo que libera só o PC com Windows 98.

**2. Windows**

Baixe em [Releases](../../releases): `TG98-2.0.1.zip` para Windows 95, 98 e ME, ou `TG98-2.0.1-NT4-PowerPC.zip` para Windows NT 4.0 em PowerPC. Ponha os arquivos numa pasta e abra o `TG98.EXE`: na primeira vez ele pede o endereço da ponte, a porta e a chave (a mesma KEY) e guarda tudo no `TG98.INI`. O `TG98.INI` da versão 1.x serve sem mudar nada, e a ponte 1.3 também.

### Compilar

- **No Windows 98:** `BUILD.BAT` (Dev-C++ 4.9.9.2 / GCC 3.4) ou `BUILDOW.BAT` (Open Watcom 1.9).
- **No Linux ou no macOS:** `WATCOM=/caminho/do/open-watcom-v2 client/build.sh`
- **Para Windows NT 4.0 PowerPC:** `WATCOM=/caminho/do/open-watcom-v2 client/ntppc/build.sh` (precisa de Docker e Python 3). O GCC compila o mesmo `TG98.C` e o `elf2pe.py` transforma o resultado num programa do Windows: `client/ntppc/build/TG98.EXE`

O GCC e o Watcom tratam `.C` maiúsculo como C++, por isso os scripts forçam C com `-x c` e `-cc`.

A lista de emojis é o `gateway/emoji.txt`; a ordem das linhas é o número do emoji, então só acrescente no fim. Depois de mudar, rode `python3 client/mkemoji.py /pasta/com/twemoji/72x72` (precisa do Pillow) para refazer `EMOJI.BMP`, `EMOJIM.BMP` e `EMOJI.H`, e copie o `emoji.txt` novo para junto do `gateway.py`. O ícone e os desenhos dos botões saem de `python3 client/mkart.py`.

Testado no Windows 95 (640×480 em 256 cores e 800×600) e no Windows NT 4.0 PowerPC (1024×768), os dois em emulador. Ainda sem teste: Windows 98 e ME na versão 2.0, NT 4.0 em Intel, um PowerPC de verdade e as duas compilações por `.BAT`.

### Protocolo

Texto puro em Windows-1252, uma linha por item, campos separados por TAB. A primeira linha é `OK...` ou `ERRO<TAB>motivo`, e as quebras de linha dentro de uma mensagem vêm como `0x1F`. As rotas estão na tabela da seção em inglês.

Com `&p=1` em `/messages` (o TG98 1.3 manda), a mensagem com foto ganha um sexto campo, `LxA`, que é o tamanho em que `/photo?chat=ID&msg=ID` devolve a foto (BMP de 8 bits, até 240×180, ou 640×480 com `big=1`), e o texto fica só com a legenda. Sem isso a foto continua vindo como `[foto] legenda`. A ponte baixa o menor tamanho do Telegram que cobre a caixa e guarda os BMPs em `gateway/fotos/` (os 400 mais novos).

Com `&e=1` (o TG98 1.2 manda), cada emoji do `emoji.txt` vem como `0x1E` mais dois caracteres, `'0' + n / 64` e `'0' + n % 64`, onde `n` é a linha dele no arquivo. Sem isso os emojis viram texto, então o TG98 1.0 e 1.1 continuam funcionando. No `/send`, `:nome:` vira o emoji.

### Privacidade e segurança

A ponte guarda uma sessão completa da sua conta do Telegram (`tg98.session`), então proteja esse arquivo como uma senha. O tráfego entre o 98 e a ponte é HTTP sem criptografia; use só numa rede de confiança.

O TG98 não tem ligação com o Telegram.

### Créditos

Imagens dos emojis: [Twemoji](https://github.com/jdecked/twemoji), do Twitter, Inc. e outros colaboradores, sob a licença [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/). Foram reduzidas para 16×16 no `client/EMOJI.BMP`.
