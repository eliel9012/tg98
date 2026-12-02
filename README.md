# TG98 — Telegram for Windows 98

**[English](#english) · [Português](#português)**

![TG98 group chat](docs/screenshots/group-chat.png)

---

## English

TG98 is a native Telegram client for Windows 95/98/ME. It is about 128 KB (most of it the emoji images), written in C89 against plain Win32 and Winsock 1.1, with no DirectX, no .NET and no extra DLLs.

Windows 98 can't speak MTProto or modern TLS, so a small **gateway** does that part. It runs on any Linux box (a Raspberry Pi works fine), logs in to *your* Telegram account with [Telethon](https://github.com/LonamiWebs/Telethon) and offers TG98 a tiny HTTP/1.0 text protocol on the local network.

```
Windows 98 (TG98.EXE) --HTTP/1.0, cp1252--> gateway.py (Linux) --MTProto--> Telegram
```

### Features

- Chat list with colored initials avatars, last message preview, time and unread counter (gray when muted)
- Chat bubbles: yours on the right in green, received on the left, with the sender's name in groups
- Long messages wrap and scroll in a custom view (the Win9x listbox caps item height at 255 px, so TG98 doesn't use one)
- New messages arrive by long-poll: the window flashes, the tray icon changes and the PC beeps
- Enter sends, Shift+Enter adds a line break, double-click a bubble to copy it, F5 refreshes
- Minimize to tray; only one instance runs at a time
- Accented text is handled in Windows-1252
- Color emoji: 233 common ones (Twemoji, 16×16) are drawn in messages, previews and names, and a smiley button opens an emoji picker. Picked emoji go out as `:name:` and the gateway turns them back into real emoji. Others become text, such as `:-D`
- Photos: received photos appear inside the bubble (up to 240×180), loaded one at a time as you scroll to them. Double-click a photo to open it larger (up to 640×480). The gateway converts them to 8-bit BMP, so Windows 98 needs no JPEG decoder
- Uses MS Sans Serif, the Windows 9x system font, so it looks at home on 98

### Screenshots

| Start | Emoji picker |
|---|---|
| ![Start](docs/screenshots/start.png) | ![Emoji picker](docs/screenshots/emoji-picker.png) |

| Photo in a chat | Double-click: larger photo |
|---|---|
| ![Photo](docs/screenshots/photo.png) | ![Photo viewer](docs/screenshots/photo-viewer.png) |

| Private chat | |
|---|---|
| ![Private chat](docs/screenshots/private-chat.png) | |

| About box | Built with Open Watcom v2 (0 warnings) |
|---|---|
| ![About](docs/screenshots/about.png) | ![Open Watcom build](docs/screenshots/open-watcom-build.png) |

These screenshots come from Wine (with Wine's MS Sans Serif clone) and a test gateway, and the conversations and photos in them are made up.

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

**2. Windows 98**

Download `TG98-1.3.zip` from [Releases](../../releases). Put `TG98.EXE` and `TG98.INI` in a folder, then set `host=` (the gateway's IP) and `key=` (the same KEY) in `TG98.INI`. Open `TG98.EXE`.

### Building

- **On Windows 98:** `BUILD.BAT` (Dev-C++ 4.9.9.2 / GCC 3.4) or `BUILDOW.BAT` (Open Watcom 1.9).
- **On Linux:** `WATCOM=/path/to/open-watcom-v2 client/build.sh`

Uppercase `.C` is treated as C++ by both GCC and Watcom, so the scripts force C with `-x c` and `-cc`.

The emoji list is `gateway/emoji.txt`; its line order is the emoji number, so only add new ones at the end. After changing it, run `python3 client/mkemoji.py /folder/with/twemoji/72x72` (Pillow needed) to rebuild `EMOJI.BMP`, `EMOJIM.BMP` and `EMOJI.H`, and copy the new `emoji.txt` next to `gateway.py`.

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

O TG98 é um cliente de Telegram nativo para Windows 95/98/ME. Tem uns 128 KB (a maior parte são as imagens dos emojis) e é escrito em C89 com Win32 puro e Winsock 1.1, sem DirectX, sem .NET e sem DLLs extras.

O Windows 98 não fala MTProto nem TLS moderno, então uma pequena **ponte** (gateway) faz essa parte. Ela roda em qualquer Linux (um Raspberry Pi serve), entra na *sua* conta do Telegram com o [Telethon](https://github.com/LonamiWebs/Telethon) e oferece ao TG98 um protocolo HTTP/1.0 de texto na rede local.

```
Windows 98 (TG98.EXE) --HTTP/1.0, cp1252--> gateway.py (Linux) --MTProto--> Telegram
```

### Recursos

- Lista de conversas com avatar de iniciais coloridas, prévia da última mensagem, hora e contador de não lidas (cinza quando silenciada)
- Balões: os seus à direita em verde, os recebidos à esquerda, com o nome de quem mandou nos grupos
- Mensagens longas quebram a linha e rolam num painel próprio (o listbox do Win9x limita cada item a 255 px, por isso o TG98 não usa um)
- Mensagens novas chegam por long-poll: a janela pisca, o ícone da bandeja muda e o PC apita
- Enter envia, Shift+Enter quebra a linha, duplo clique num balão copia a mensagem, F5 atualiza
- Minimizar deixa o TG98 só na bandeja; só abre uma cópia por vez
- Acentos funcionam em Windows-1252
- Emojis coloridos: 233 dos mais usados (Twemoji, 16×16) aparecem nas mensagens, prévias e nomes, e o botão do sorriso abre uma tabela de emojis. O escolhido vai como `:nome:` e a ponte o transforma no emoji de verdade. Os outros viram texto, como `:-D`
- Fotos: as fotos recebidas aparecem dentro do balão (até 240×180) e carregam uma por vez, conforme aparecem na tela. Duplo clique abre a foto grande (até 640×480). A ponte converte em BMP de 8 bits, então o 98 não precisa decodificar JPEG
- Usa a MS Sans Serif, a fonte de sistema do Windows 9x, para combinar com o 98

### Imagens

| Início | Tabela de emojis |
|---|---|
| ![Início](docs/screenshots/start.png) | ![Tabela de emojis](docs/screenshots/emoji-picker.png) |

| Foto na conversa | Duplo clique: foto grande |
|---|---|
| ![Foto](docs/screenshots/photo.png) | ![Foto grande](docs/screenshots/photo-viewer.png) |

| Conversa | |
|---|---|
| ![Conversa](docs/screenshots/private-chat.png) | |

| Sobre | Compilado com o Open Watcom v2 (0 avisos) |
|---|---|
| ![Sobre](docs/screenshots/about.png) | ![Compilação no Open Watcom](docs/screenshots/open-watcom-build.png) |

As imagens foram feitas no Wine (com o clone da MS Sans Serif do Wine) e uma ponte de teste, e as conversas e fotos nelas são inventadas.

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

**2. Windows 98**

Baixe o `TG98-1.3.zip` em [Releases](../../releases). Ponha o `TG98.EXE` e o `TG98.INI` numa pasta e preencha `host=` (IP da ponte) e `key=` (a mesma KEY) no `TG98.INI`. Abra o `TG98.EXE`.

### Compilar

- **No Windows 98:** `BUILD.BAT` (Dev-C++ 4.9.9.2 / GCC 3.4) ou `BUILDOW.BAT` (Open Watcom 1.9).
- **No Linux:** `WATCOM=/caminho/do/open-watcom-v2 client/build.sh`

O GCC e o Watcom tratam `.C` maiúsculo como C++, por isso os scripts forçam C com `-x c` e `-cc`.

A lista de emojis é o `gateway/emoji.txt`; a ordem das linhas é o número do emoji, então só acrescente no fim. Depois de mudar, rode `python3 client/mkemoji.py /pasta/com/twemoji/72x72` (precisa do Pillow) para refazer `EMOJI.BMP`, `EMOJIM.BMP` e `EMOJI.H`, e copie o `emoji.txt` novo para junto do `gateway.py`.

### Protocolo

Texto puro em Windows-1252, uma linha por item, campos separados por TAB. A primeira linha é `OK...` ou `ERRO<TAB>motivo`, e as quebras de linha dentro de uma mensagem vêm como `0x1F`. As rotas estão na tabela da seção em inglês.

Com `&p=1` em `/messages` (o TG98 1.3 manda), a mensagem com foto ganha um sexto campo, `LxA`, que é o tamanho em que `/photo?chat=ID&msg=ID` devolve a foto (BMP de 8 bits, até 240×180, ou 640×480 com `big=1`), e o texto fica só com a legenda. Sem isso a foto continua vindo como `[foto] legenda`. A ponte baixa o menor tamanho do Telegram que cobre a caixa e guarda os BMPs em `gateway/fotos/` (os 400 mais novos).

Com `&e=1` (o TG98 1.2 manda), cada emoji do `emoji.txt` vem como `0x1E` mais dois caracteres, `'0' + n / 64` e `'0' + n % 64`, onde `n` é a linha dele no arquivo. Sem isso os emojis viram texto, então o TG98 1.0 e 1.1 continuam funcionando. No `/send`, `:nome:` vira o emoji.

### Privacidade e segurança

A ponte guarda uma sessão completa da sua conta do Telegram (`tg98.session`), então proteja esse arquivo como uma senha. O tráfego entre o 98 e a ponte é HTTP sem criptografia; use só numa rede de confiança.

O TG98 não tem ligação com o Telegram.

### Créditos

Imagens dos emojis: [Twemoji](https://github.com/jdecked/twemoji), do Twitter, Inc. e outros colaboradores, sob a licença [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/). Foram reduzidas para 16×16 no `client/EMOJI.BMP`.
