#!/usr/bin/env python3
"""Login do Telegram 98 na sua conta. Rode uma vez, de forma interativa:
   ~/tg98/.venv/bin/python ~/tg98/login.py
Pede o telefone (+55...), o código que chega no Telegram e, se houver, a senha de duas etapas.
A sessão fica em ~/tg98/tg98.session (só o usuário pi lê)."""
import asyncio
import os
import subprocess

from telethon import TelegramClient

from gateway import HERE, load_env


def ask_api():
    """Na primeira vez, pede o api_id e o api_hash (my.telegram.org, API development tools) e grava no tg98.env."""
    env = load_env()
    if env.get("API_ID", "").isdigit() and len(env.get("API_HASH", "")) == 32:
        return env
    print("Crie o app em https://my.telegram.org -> API development tools (qualquer nome, plataforma Desktop).")
    api_id = input("api_id: ").strip()
    api_hash = input("api_hash: ").strip()
    if not api_id.isdigit() or len(api_hash) != 32:
        raise SystemExit("api_id deve ser numero e api_hash ter 32 caracteres.")
    path = os.path.join(HERE, "tg98.env")
    lines = [l for l in open(path, encoding="utf-8") if not l.startswith(("API_ID=", "API_HASH="))]
    lines += [f"API_ID={api_id}\n", f"API_HASH={api_hash}\n"]
    with open(path, "w", encoding="utf-8") as handle:
        handle.writelines(lines)
    os.chmod(path, 0o600)
    return load_env()


async def main():
    env = ask_api()
    client = TelegramClient(os.path.join(HERE, "tg98"), int(env["API_ID"]), env["API_HASH"],
                            device_model="Windows 98 (TG98)", system_version="Windows 98 SE", app_version="TG98 1.0")
    await client.start()
    me = await client.get_me()
    print(f"\nLogado como {me.first_name} ({'@' + me.username if me.username else me.phone}).")
    await client.disconnect()
    os.chmod(os.path.join(HERE, "tg98.session"), 0o600)
    subprocess.run(["sudo", "systemctl", "restart", "tg98"], check=False)
    print("Serviço tg98 reiniciado. Pode abrir o TG98.EXE no Windows 98.")


asyncio.run(main())
