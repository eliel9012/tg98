#!/usr/bin/env python3
"""Telegram 98: ponte entre a sua conta do Telegram (Telethon) e o TG98.EXE do Windows 98.

O 98 não fala o protocolo do Telegram; este programa fala por ele e oferece um HTTP/1.0 bem simples.
Texto em windows-1252, uma linha por item, campos separados por TAB. A primeira linha é
"OK..." ou "ERRO<TAB>motivo". Quebras de linha dentro de uma mensagem vêm como 0x1F.

  GET  /ping?k=KEY                          OK  nome  seq
  GET  /dialogs?k=KEY&n=40                  id  nao_lidas  silencioso  titulo  hora  previa
  GET  /messages?k=KEY&chat=ID&n=40&read=1  msg_id  hora  saida  remetente  texto
  POST /send?k=KEY&chat=ID   corpo=texto    OK  msg_id
  GET  /poll?k=KEY&since=SEQ&wait=25        OK  seq   e depois: seq  chat_id  saida  silencioso  titulo  remetente  texto

  GET  /photo?k=KEY&chat=ID&msg=ID[&big=1]  a foto da mensagem em BMP de 8 bits (até 240x180, ou 640x480 com big=1)

Com &p=1 em /messages (TG98 1.3), a mensagem com foto ganha um 6º campo "LxA" (tamanho em que a foto
vem de /photo) e o texto fica só com a legenda, sem "[foto]". Sem p=1 nada muda para o TG98 1.0-1.2.

Com &e=1 em qualquer rota, os emojis de emoji.txt vêm como 0x1E + 2 caracteres (0x30 + n // 64, 0x30 + n % 64),
onde n é a linha do emoji no arquivo; o TG98 1.2 desenha a imagem. Sem e=1 eles viram texto, como ":D".
No envio, :nome: (os nomes de emoji.txt, como :joinha:) vira o emoji.
"""
import asyncio
import collections
import datetime
import hmac
import io
import logging
import os
import re
import sys
import time
import unicodedata
import urllib.parse

from telethon import TelegramClient, events, utils
from telethon.tl import types

HERE = os.path.dirname(os.path.abspath(__file__))
PHOTO_DIR = os.path.join(HERE, "fotos")
PHOTO_KEEP = 400                 # BMPs guardados em fotos/ (os mais velhos saem)
PHOTO_SMALL = (240, 180)
PHOTO_BIG = (640, 480)
log = logging.getLogger("tg98")

EMOJI = {
    "\U0001F600": ":D", "\U0001F603": ":D", "\U0001F604": ":D", "\U0001F601": ":D", "\U0001F602": "kkk",
    "\U0001F923": "kkk", "\U0001F642": ":)", "\U0001F60A": ":)", "\U0001F609": ";)", "\U0001F61B": ":P",
    "\U0001F61C": ";P", "\U0001F610": ":|", "\U0001F641": ":(", "\U0001F622": ":'(", "\U0001F62D": ":'(",
    "\U0001F620": ">:(", "\U0001F621": ">:(", "\U0001F62E": ":O", "\U0001F631": ":O", "\U0001F60D": "<3",
    "\U0001F618": ":*", "❤": "<3", "\U0001F494": "</3", "\U0001F44D": "(ok)", "\U0001F44E": "(nao)",
    "\U0001F64F": "(obrigado)", "\U0001F44F": "(palmas)", "\U0001F525": "(fogo)", "\U0001F389": "(festa)",
    "✅": "[v]", "❌": "[x]", "⚠": "/!\\", "\U0001F914": "(hmm)", "\U0001F605": "^^'",
    "\U0001F60E": "B)", "\U0001F634": "(zzz)", "\U0001F680": "(foguete)", "\U0001F4F7": "(foto)",
    "\U0001F5A5": "(PC)", "\U0001F4A4": "(zzz)", "\U0001F916": "(robo)", "\U0001F50C": "(tomada)",
}
SKIP = {"\ufe0f", "\ufe0e"}
ZWJ = "\u200d"


def load_emoji():
    """emoji.txt: emoji<TAB>nome. A posição no arquivo é o número do emoji no TG98."""
    codes, names = {}, {}
    try:
        lines = open(os.path.join(HERE, "emoji.txt"), encoding="utf-8").read().splitlines()
    except OSError:
        return codes, names
    for line in lines:
        if line.startswith("#") or "\t" not in line:
            continue
        emoji, name = line.split("\t", 1)
        n = len(codes)
        codes[emoji] = "\x1e" + chr(0x30 + n // 64) + chr(0x30 + n % 64)
        # ❤, ☀, ✌...: sem o seletor U+FE0F o Telegram mostra o símbolo de texto, não o emoji
        names[name] = emoji + "\ufe0f" if len(emoji) == 1 and ord(emoji) < 0x1F000 else emoji
    return codes, names


EMOJI_CODE, EMOJI_NAME = load_emoji()
SHORTCODE = re.compile(r":([a-z0-9]+):")


def load_env():
    values = {}
    for line in open(os.path.join(HERE, "tg98.env"), encoding="utf-8"):
        if "=" in line and not line.lstrip().startswith("#"):
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip().strip("'\"")
    return values


def to98(text, emoji=False):
    """Texto moderno -> windows-1252, sem TAB e com 0x1F no lugar das quebras de linha."""
    out = []
    chars = [c for c in (text or "").replace("\r\n", "\n") if c not in SKIP and not 0x1F3FB <= ord(c) <= 0x1F3FF]
    i = 0
    while i < len(chars):
        char = chars[i]
        i += 1
        if char == ZWJ:
            i += 1          # 🤦‍♂: fica só o primeiro emoji da sequência
            continue
        if emoji:
            pair = char + chars[i] if i < len(chars) else ""
            if pair in EMOJI_CODE:      # bandeiras: duas letras regionais
                out.append(EMOJI_CODE[pair])
                i += 1
                continue
            if char in EMOJI_CODE:
                out.append(EMOJI_CODE[char])
                continue
        if char == "\n":
            out.append("\x1f")
        elif char == "\t":
            out.append(" ")
        elif char in EMOJI:
            out.append(EMOJI[char])
        else:
            try:
                char.encode("cp1252")
                out.append(char)
            except UnicodeEncodeError:
                plain = unicodedata.normalize("NFKD", char).encode("cp1252", "ignore").decode("cp1252")
                out.append(plain or ("*" if ord(char) > 0x2000 else "?"))
    return "".join(out).replace("\x00", "")


def from98(text):
    """Texto do 98 -> Unicode, com :nome: virando emoji."""
    text = text.replace("\r\n", "\n").replace("\x1f", "\n").strip()
    return SHORTCODE.sub(lambda m: EMOJI_NAME.get(m.group(1), m.group(0)), text)


def hour(date):
    local = date.astimezone()
    if local.date() == datetime.datetime.now().astimezone().date():
        return local.strftime("%H:%M")
    return local.strftime("%d/%m %H:%M")


def photo_size(message, box=PHOTO_SMALL):
    """Tamanho (largura, altura) em que /photo devolve a foto, ou None se a mensagem não tem foto."""
    photo = getattr(message, "photo", None) if isinstance(message.media, types.MessageMediaPhoto) else None
    sizes = [s for s in getattr(photo, "sizes", []) or [] if getattr(s, "w", 0) and getattr(s, "h", 0)]
    if not sizes:
        return None
    big = max(sizes, key=lambda s: s.w * s.h)
    scale = min(box[0] / big.w, box[1] / big.h, 1.0)
    return max(1, round(big.w * scale)), max(1, round(big.h * scale))


def pick_thumb(photo, box):
    """O menor tamanho do Telegram que ainda cobre a caixa (economiza download)."""
    sizes = [s for s in getattr(photo, "sizes", []) or [] if getattr(s, "w", 0) and getattr(s, "type", "")]
    if not sizes:
        return None
    sizes.sort(key=lambda s: s.w * s.h)
    for size in sizes:
        if size.w >= box[0] or size.h >= box[1]:
            return size.type            # o Telethon aceita a letra do tamanho ("m", "x", "y"...)
    return sizes[-1].type


def to_bmp(data, size):
    from PIL import Image
    im = Image.open(io.BytesIO(data)).convert("RGB")
    im = im.resize(size, Image.LANCZOS)
    out = io.BytesIO()
    palette = im.quantize(256)                                   # 256 cores escolhidas para esta foto
    im.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG).save(out, "BMP")   # com pontilhado, sem faixas
    return out.getvalue()


def describe(message):
    """Texto da mensagem, ou uma etiqueta para mídia."""
    text = message.message or ""
    media = message.media
    label = ""
    if isinstance(media, types.MessageMediaPhoto):
        label = "[foto]"
    elif isinstance(media, types.MessageMediaDocument) and media.document:
        doc = media.document
        attrs = {type(a): a for a in getattr(doc, "attributes", [])}
        if types.DocumentAttributeSticker in attrs:
            label = "[figurinha " + (attrs[types.DocumentAttributeSticker].alt or "") + "]"
        elif types.DocumentAttributeAudio in attrs:
            label = "[audio de voz]" if attrs[types.DocumentAttributeAudio].voice else "[musica]"
        elif types.DocumentAttributeVideo in attrs:
            label = "[video redondo]" if attrs[types.DocumentAttributeVideo].round_message else "[video]"
        elif types.DocumentAttributeAnimated in attrs:
            label = "[GIF]"
        else:
            name = next((a.file_name for a in doc.attributes if isinstance(a, types.DocumentAttributeFilename)), "")
            label = f"[arquivo {name}]".replace(" ]", "]")
    elif isinstance(media, types.MessageMediaGeo):
        label = "[localizacao]"
    elif isinstance(media, types.MessageMediaContact):
        label = "[contato]"
    elif isinstance(media, types.MessageMediaPoll):
        label = "[enquete]"
    elif isinstance(media, types.MessageMediaWebPage):
        label = ""
    elif media is not None:
        label = "[midia]"
    if isinstance(message, types.MessageService) or getattr(message, "action", None):
        label = "[aviso do grupo]"
    return (label + " " + text).strip() if label else text


class Gateway:
    def __init__(self, client, key):
        self.client = client
        self.key = key.encode()
        self.me = ""
        self.seq = 0
        self.events = collections.deque(maxlen=300)
        self.changed = asyncio.Condition()
        self.muted = set()
        self.titles = {}
        self.muted_at = 0

    async def refresh_dialogs(self, limit=60):
        dialogs = await self.client.get_dialogs(limit=limit)
        now = datetime.datetime.now(datetime.timezone.utc)
        muted = set()
        for dialog in dialogs:
            self.titles[dialog.id] = utils.get_display_name(dialog.entity) or str(dialog.id)
            settings = getattr(dialog.dialog, "notify_settings", None)
            until = getattr(settings, "mute_until", None)
            if (until and until > now) or (dialog.is_channel and not dialog.is_group):
                muted.add(dialog.id)
        self.muted, self.muted_at = muted, time.monotonic()
        return dialogs

    async def on_message(self, event):
        message = event.message
        chat_id = event.chat_id
        if chat_id not in self.titles or time.monotonic() - self.muted_at > 300:
            try:
                await self.refresh_dialogs()
            except Exception as error:  # noqa: BLE001 - só para não perder o aviso
                log.warning("dialogs: %s", error)
        sender = ""
        if not message.out:
            try:
                sender = utils.get_display_name(await event.get_sender())
            except Exception:  # noqa: BLE001
                sender = ""
        async with self.changed:
            self.seq += 1
            self.events.append((self.seq, chat_id, int(message.out), int(chat_id in self.muted),
                                self.titles.get(chat_id, str(chat_id)), sender, describe(message)))
            self.changed.notify_all()

    async def entity(self, chat):
        try:
            return await self.client.get_input_entity(int(chat))
        except (ValueError, TypeError):
            await self.refresh_dialogs(200)
            return await self.client.get_input_entity(int(chat))

    # --- rotas -------------------------------------------------------------
    async def route(self, method, path, query, body):
        get = lambda name, default="": query.get(name, [default])[0]  # noqa: E731
        if not hmac.compare_digest(get("k").encode(), self.key):
            return 403, [["ERRO", "chave errada (veja key= no TG98.INI)"]]
        if path == "/ping":
            return 200, [["OK", self.me, str(self.seq)]]
        if path == "/dialogs":
            limit = max(1, min(int(get("n", "40") or 40), 100))
            lines = [["OK"]]
            for dialog in await self.refresh_dialogs(limit):
                last = dialog.message
                preview = describe(last) if last else ""
                when = hour(last.date) if last and last.date else ""
                lines.append([str(dialog.id), str(dialog.unread_count), str(int(dialog.id in self.muted)),
                                        self.titles[dialog.id], when, preview[:80]])
            return 200, lines
        if path == "/messages":
            entity = await self.entity(get("chat"))
            limit = max(1, min(int(get("n", "40") or 40), 200))
            messages = await self.client.get_messages(entity, limit=limit)
            lines = [["OK"]]
            names = {}
            for message in reversed(messages):
                if message.out:
                    who = "Eu"
                else:
                    sid = message.sender_id
                    if sid not in names:
                        try:
                            names[sid] = utils.get_display_name(await message.get_sender()) or ""
                        except Exception:  # noqa: BLE001
                            names[sid] = ""
                    who = names[sid]
                size = photo_size(message) if get("p") == "1" else None
                if size:
                    lines.append([str(message.id), hour(message.date), str(int(message.out)), who,
                                  message.message or "", "%dx%d" % size])
                else:
                    lines.append([str(message.id), hour(message.date), str(int(message.out)), who, describe(message)])
            if get("read") == "1" and messages:
                await self.client.send_read_acknowledge(entity, max_id=messages[0].id)
            return 200, lines
        if path == "/photo":
            return await self.photo(get("chat"), get("msg"), get("big") == "1")
        if path == "/send" and method == "POST":
            text = from98(body.decode("cp1252", "replace"))
            if not text:
                return 400, [["ERRO", "mensagem vazia"]]
            sent = await self.client.send_message(await self.entity(get("chat")), text[:4000])
            return 200, [["OK", str(sent.id)]]
        if path == "/poll":
            since = int(get("since", "0") or 0)
            wait = max(0, min(int(get("wait", "25") or 25), 55))
            if since <= 0 or since > self.seq:
                return 200, [["OK", str(self.seq)]]
            async with self.changed:
                if self.seq == since and wait:
                    try:
                        await asyncio.wait_for(self.changed.wait_for(lambda: self.seq > since), wait)
                    except asyncio.TimeoutError:
                        pass
                fresh = [e for e in self.events if e[0] > since]
                lines = [["OK", str(self.seq)]]
            for seq, chat_id, out, muted, title, sender, text in fresh:
                lines.append([str(seq), str(chat_id), str(out), str(muted), title, sender, text])
            return 200, lines
        return 404, [["ERRO", "rota desconhecida"]]

    async def photo(self, chat, msg, big):
        if not re.fullmatch(r"-?\d+", chat or "") or not re.fullmatch(r"\d+", msg or ""):
            return 400, [["ERRO", "chat/msg invalidos"]]
        path = os.path.join(PHOTO_DIR, "%s_%s%s.bmp" % (chat, msg, "_g" if big else ""))
        if os.path.exists(path):
            with open(path, "rb") as f:
                return 200, f.read()
        message = await self.client.get_messages(await self.entity(chat), ids=int(msg))
        box = PHOTO_BIG if big else PHOTO_SMALL
        size = photo_size(message, box) if message and message.media else None
        if not size:
            return 404, [["ERRO", "mensagem sem foto"]]
        data = await self.client.download_media(message, file=bytes, thumb=pick_thumb(message.photo, box))
        if not data:
            return 404, [["ERRO", "foto indisponivel"]]
        bmp = await asyncio.get_running_loop().run_in_executor(None, to_bmp, data, size)
        os.makedirs(PHOTO_DIR, exist_ok=True)
        with open(path + ".tmp", "wb") as f:
            f.write(bmp)
        os.replace(path + ".tmp", path)
        old = sorted((e.stat().st_mtime, e.path) for e in os.scandir(PHOTO_DIR) if e.name.endswith(".bmp"))
        for _, name in old[:-PHOTO_KEEP]:
            os.remove(name)
        return 200, bmp

    async def handle(self, reader, writer):
        status, lines = 500, [["ERRO", "falha interna"]]
        emoji = False
        peer = writer.get_extra_info("peername")
        try:
            head = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 15)
            request, *header_lines = head.decode("latin-1").split("\r\n")
            method, target, _ = request.split(" ", 2)
            headers = {}
            for line in header_lines:
                if ":" in line:
                    name, value = line.split(":", 1)
                    headers[name.strip().lower()] = value.strip()
            length = min(int(headers.get("content-length", "0") or 0), 16384)
            body = await asyncio.wait_for(reader.readexactly(length), 15) if length else b""
            url = urllib.parse.urlsplit(target)
            query = urllib.parse.parse_qs(url.query)
            emoji = query.get("e", ["0"])[0] == "1"
            status, lines = await self.route(method.upper(), url.path, query, body)
        except (asyncio.IncompleteReadError, asyncio.TimeoutError, asyncio.LimitOverrunError, ValueError) as error:
            status, lines = 400, [["ERRO", f"pedido invalido ({type(error).__name__})"]]
        except Exception as error:  # noqa: BLE001 - devolve o erro ao 98 em vez de derrubar
            log.exception("erro atendendo %s", peer)
            status, lines = 500, [["ERRO", f"{type(error).__name__}: {error}"[:200]]]
        if isinstance(lines, bytes):
            payload, ctype = lines, "image/bmp"
        else:
            payload = "".join("\t".join(to98(field, emoji) for field in line) + "\r\n" for line in lines).encode("cp1252", "replace")
            ctype = "text/plain; charset=windows-1252"
        reason = {200: "OK", 400: "Bad Request", 403: "Forbidden", 404: "Not Found"}.get(status, "Error")
        writer.write((f"HTTP/1.0 {status} {reason}\r\nContent-Type: {ctype}\r\n"
                      f"Content-Length: {len(payload)}\r\nConnection: close\r\n\r\n").encode() + payload)
        try:
            await writer.drain()
        finally:
            writer.close()


async def main():
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    env = load_env()
    if not env.get("API_ID", "").isdigit():
        log.error("Falta API_ID/API_HASH. Rode: ~/tg98/.venv/bin/python ~/tg98/login.py")
        sys.exit(3)
    client = TelegramClient(os.path.join(HERE, "tg98"), int(env["API_ID"]), env["API_HASH"],
                            device_model="Windows 98 (TG98)", system_version="Windows 98 SE", app_version="TG98 1.3")
    await client.connect()
    if not await client.is_user_authorized():
        log.error("Sem login. Rode: ~/tg98/.venv/bin/python ~/tg98/login.py")
        sys.exit(3)
    gateway = Gateway(client, env["KEY"])
    gateway.me = utils.get_display_name(await client.get_me())
    await gateway.refresh_dialogs()
    client.add_event_handler(gateway.on_message, events.NewMessage())
    port = int(env.get("PORT", "9870"))
    server = await asyncio.start_server(gateway.handle, "0.0.0.0", port)
    log.info("Telegram 98 pronto para %s na porta %d", gateway.me, port)
    async with server:
        await client.run_until_disconnected()


if __name__ == "__main__":
    asyncio.run(main())
