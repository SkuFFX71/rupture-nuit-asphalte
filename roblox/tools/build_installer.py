#!/usr/bin/env python3
"""Génère Installer-Studio.lua : un script à coller dans la barre de commande de Roblox Studio
qui crée tous les scripts du jeu, sans Rojo. À relancer après chaque modification de src/."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
OUT = ROOT / "Installer-Studio.lua"

TARGETS = [
    ("shared", 'game:GetService("ReplicatedStorage")'),
    ("server", 'game:GetService("ServerScriptService")'),
    ("client", 'game:GetService("StarterPlayer"):WaitForChild("StarterPlayerScripts")'),
]


def kind(path: Path):
    name = path.name
    if name.endswith(".server.luau"):
        return name[: -len(".server.luau")], "Script"
    if name.endswith(".client.luau"):
        return name[: -len(".client.luau")], "LocalScript"
    return name[: -len(".luau")], "ModuleScript"


def long_string(source: str) -> str:
    level = 1
    while f"]{'=' * level}]" in source:
        level += 1
    eq = "=" * level
    return f"[{eq}[\n{source}]{eq}]"


def main():
    out = [
        "-- Rupture · version Roblox : installateur pour Roblox Studio (fichier généré par tools/build_installer.py).",
        "-- 1. Ouvre une place vide (modèle « Baseplate »).",
        "-- 2. Affichage > Barre de commande (View > Command Bar).",
        "-- 3. Colle tout ce fichier dans la barre de commande et appuie sur Entrée.",
        "-- 4. Clique sur Jouer (F5).",
        "",
        "local function install(parent, name, className, source)",
        "\tlocal script = Instance.new(className)",
        "\tscript.Name = name",
        "\tscript.Source = source",
        "\tscript.Parent = parent",
        "end",
        "",
        "local function freshFolder(parent)",
        '\tlocal old = parent:FindFirstChild("Rupture")',
        "\tif old then old:Destroy() end",
        '\tlocal folder = Instance.new("Folder")',
        '\tfolder.Name = "Rupture"',
        "\tfolder.Parent = parent",
        "\treturn folder",
        "end",
        "",
    ]
    for sub, service in TARGETS:
        var = f"dossier_{sub}"
        out.append(f"local {var} = freshFolder({service})")
        for path in sorted((SRC / sub).glob("*.luau")):
            name, cls = kind(path)
            source = path.read_text(encoding="utf-8")
            out.append(f'install({var}, "{name}", "{cls}", {long_string(source)})')
        out.append("")
    out.append('print("[Rupture] Installation terminée : clique sur Jouer (F5).")')
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"{OUT.relative_to(ROOT)} : {OUT.stat().st_size // 1024} Ko")


if __name__ == "__main__":
    main()
