import yaml

with open("programa_mips.txt", "r", encoding="utf-8") as f:
  linhas = [linha.strip() for linha in f if linha.strip()]

dados = {"itens": linhas}

with open("saida.yaml", "w", encoding="utf-8") as f:
  yaml.safe_dump(dados, f, allow_unicode=True, sort_keys=False)
