#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	MakeHelp.py
#	目的		:	利用者向けの説明(docs/01～06)を HTML にして、実行ファイルに添える。
#					使い方: python MakeHelp.py <docsのフォルダー> <出力先> <版> [en]
#					en を付けると英語の説明(docs/en)。日本語の説明と同じ場所の en に出す
#	備考		:	標準ライブラリだけを使う。扱う Markdown は、docs で使っている書き方だけ
#	作成		:	2026/12/31	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
import html
import os
import pathlib
import re
import shutil
import sys

STYLE = """
:root { color-scheme: light dark; --fg:#1f2328; --bg:#fff; --sub:#59636e; --line:#d1d9e0; --code:#f3f5f7; --link:#0969da; }
@media (prefers-color-scheme: dark) {
	:root { --fg:#e6e9ed; --bg:#16191d; --sub:#9aa4af; --line:#3a424b; --code:#22272d; --link:#6cb0ff; } }
* { box-sizing: border-box; }
body { margin:0; color:var(--fg); background:var(--bg); line-height:1.75;
	font-family:"Yu Gothic UI","Meiryo","Noto Sans CJK JP","Noto Sans JP",sans-serif; }
.page { display:flex; max-width:80rem; margin:0 auto; }
nav { flex:0 0 17rem; height:100vh; position:sticky; top:0; overflow-y:auto; padding:1rem; font-size:.9rem;
	border-right:1px solid var(--line); }
nav ul { list-style:none; margin:0; padding:0; }
nav li ul { padding-left:1rem; margin-bottom:.5rem; }
nav .now { font-weight:bold; }
main { flex:1; min-width:0; padding:1rem 2rem 4rem; }
a { color:var(--link); text-decoration:none; }
a:hover { text-decoration:underline; }
h1 { font-size:1.7rem; }
h2 { font-size:1.35rem; margin-top:2.5rem; border-bottom:1px solid var(--line); }
h3 { font-size:1.1rem; margin-top:1.8rem; }
img { max-width:100%; height:auto; border:1px solid var(--line); }
code { background:var(--code); padding:.1em .3em; border-radius:3px; font-family:Consolas,"Noto Sans Mono",monospace; }
pre { background:var(--code); padding:.8rem; overflow-x:auto; line-height:1.45; }
pre code { padding:0; }
.table { overflow-x:auto; }
table { border-collapse:collapse; margin:1rem 0; }
th, td { border:1px solid var(--line); padding:.3rem .7rem; text-align:left; vertical-align:top; }
th { background:var(--code); }
blockquote { margin:1rem 0; padding:0 1rem; color:var(--sub); border-left:4px solid var(--line); }
@media (max-width:50rem) { .page { display:block; } nav { height:auto; position:static; border-right:0; } }
@media print { nav { display:none; } }
"""

# 言語で変わるもの: 目次の題、版の書き方、載せる節、目次の名前、もう1つの言語の説明
TEXTS = {
	"ja": ("MuFTDR2 の説明", "版 {}", r"### (使う人へ|見本)", "目次", ("English", "en/index.html")),
	"en": ("MuFTDR2 Help", "Version {}", r"### (For users|Samples)", "Contents", ("日本語", "../index.html")),
}

ITEM = re.compile(r"( *)([-*]|\d+\.) +(.*)")


# 見出しの飛び先の名前。GitHub と同じ決まりにする
def slug(text, used):
	text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", re.sub(r"[`*]", "", text.strip()))
	name = re.sub(r"[^\w\- ]", "", text.lower()).replace(" ", "-")
	count = used.get(name, 0)
	used[name] = count + 1
	return name if count == 0 else f"{name}-{count}"


# 1つの文書を HTML にする
class Converter:
	def __init__(self, folder, pages):
		self.folder = folder		# docs のフォルダー
		self.pages = pages			# HTML にする文書の名前(拡張子なし)
		self.files = set()			# 文書が使う、添えるファイル(docs からの相対パス)
		self.heads = []				# 見出し(段, 名前, HTML)
		self.used = {}

	# リンク先を、添えたものの中のパスにする。添えないものは None
	def target(self, url):
		if re.match(r"\w+:", url) or url.startswith("#"):
			return url
		path, mark, anchor = url.partition("#")
		if path == "README.md":
			return "index.html"
		if path.endswith(".md"):
			return path[:-3] + ".html" + mark + anchor if path[:-3] in self.pages else None
		source = self.folder / path
		# 英語の説明は、画像と見本の一部を日本語の説明と共に使う
		if (path.startswith("..") and not re.match(r"\.\./(img|sample)(/|$)", path)) or not source.exists():
			return None
		names = [source] if source.is_file() else [p for p in source.rglob("*") if p.is_file()]
		self.files.update(pathlib.Path(os.path.relpath(p, self.folder)).as_posix() for p in names)
		return path

	# 行の中の書式
	def inline(self, text):
		parts = re.split(r"(`+)(.+?)\1", text)
		keep = []
		out = ""
		for i in range(0, len(parts), 3):
			out += html.escape(parts[i])
			if i + 2 < len(parts):
				keep.append(f"<code>{html.escape(parts[i + 2].strip())}</code>")
				out += f"\0{len(keep) - 1}\0"

		def image(m):
			url = self.target(html.unescape(m[2]))
			return f'<img src="{html.escape(url or m[2])}" alt="{m[1]}">'

		def link(m):
			url = self.target(html.unescape(m[2]))
			return m[1] if url is None else f'<a href="{html.escape(url)}">{m[1]}</a>'

		out = re.sub(r"!\[([^\]]*)\]\(([^)\s]+)\)", image, out)
		out = re.sub(r"\[([^\]]*)\]\(([^)\s]+)\)", link, out)
		out = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", out)
		out = re.sub(r"&lt;br&gt;", "<br>", out)
		return re.sub(r"\0(\d+)\0", lambda m: keep[int(m[1])], out)

	# 表の1行を欄に分ける
	@staticmethod
	def cells(line):
		line = re.sub(r"^\||\|$", "", line.strip())
		return [c.strip().replace("\\|", "|") for c in re.split(r"(?<!\\)\|", line)]

	# 行の並びを HTML にする。箇条書きと引用の中身は、字下げを除いて同じ処理をする
	def blocks(self, lines):
		out = []
		i = 0
		while i < len(lines):
			line = lines[i]
			text = line.strip()
			if not text:
				i += 1
			elif text.startswith("```"):
				end = i + 1
				while end < len(lines) and lines[end].strip() != "```":
					end += 1
				if end >= len(lines):
					sys.exit("閉じていない ``` があります。")
				out.append("<pre><code>" + html.escape("\n".join(lines[i + 1:end])) + "</code></pre>")
				i = end + 1
			elif m := re.match(r"(#+) (.*)", text):
				name = slug(m[2], self.used)
				self.heads.append((len(m[1]), name, self.inline(m[2])))
				out.append(f'<h{len(m[1])} id="{name}">{self.inline(m[2])}</h{len(m[1])}>')
				i += 1
			elif text.startswith("|") and i + 1 < len(lines) and re.fullmatch(r"\|[\s:|-]+\|", lines[i + 1].strip()):
				end = i + 2
				while end < len(lines) and lines[end].strip().startswith("|"):
					end += 1
				row = lambda s, tag: "<tr>" + "".join(f"<{tag}>{self.inline(c)}</{tag}>" for c in self.cells(s)) + "</tr>"
				out.append('<div class="table"><table>' + row(text, "th")
					+ "\n".join(row(s, "td") for s in lines[i + 2:end]) + "</table></div>")
				i = end
			elif text.startswith(">"):
				end = i
				while end < len(lines) and lines[end].strip().startswith(">"):
					end += 1
				out.append("<blockquote>" + self.blocks([re.sub(r"^\s*> ?", "", s) for s in lines[i:end]]) + "</blockquote>")
				i = end
			elif ITEM.fullmatch(line):
				i = self.items(lines, i, out)
			else:
				end = i + 1
				while end < len(lines) and lines[end].strip() and not re.match(r"\s*(```|#+ |\||>|[-*] |\d+\. )", lines[end]):
					end += 1
				out.append("<p>" + self.inline("\n".join(s.strip() for s in lines[i:end])) + "</p>")
				i = end
		return "\n".join(out)

	# 箇条書き。続きの行は、印の後ろの位置まで字下げしたもの
	def items(self, lines, i, out):
		m = ITEM.fullmatch(lines[i])
		indent, number = len(m[1]), m[2][0].isdigit()
		tag = "ol" if number else "ul"
		start = f' start="{int(m[2][:-1])}"' if number and m[2] != "1." else ""
		out.append(f"<{tag}{start}>")
		while i < len(lines) and (m := ITEM.fullmatch(lines[i])) and len(m[1]) == indent and m[2][0].isdigit() == number:
			body = [m[3]]
			width = len(lines[i]) - len(m[3])
			i += 1
			while i < len(lines) and (not lines[i].strip() or len(lines[i]) - len(lines[i].lstrip()) > indent):
				body.append(lines[i][min(width, len(lines[i]) - len(lines[i].lstrip())):])
				i += 1
			inner = self.blocks(body)
			# 段落が1つだけの項目は、余白を付けない
			out.append("<li>" + re.sub(r"\A<p>(.*?)</p>", r"\1", inner, count=1, flags=re.S) + "</li>")
		out.append(f"</{tag}>")
		return i


def read(path):
	# 開発用の説明(dev の印の間)は載せない
	text = re.sub(r"<!-- dev -->.*?<!-- /dev -->", "", path.read_text(encoding="utf-8-sig"), flags=re.S)
	# 見本は、説明と同じフォルダーに添える
	return re.sub(r"<!--.*?-->", "", text, flags=re.S).replace("docs/en/sample", "help/en/sample").replace("docs/sample", "help/sample").expandtabs(4)


def main():
	folder, target, version = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
	lang = sys.argv[4] if len(sys.argv) > 4 else "ja"
	heading, edition, sections, contents, other = TEXTS[lang]
	names = sorted(p.stem for p in folder.glob("0[1-6]_*.md"))
	# 目次は README の、使う人への節と見本の節
	parts = re.split(r"(?m)^(?=### )", read(folder / "README.md"))
	index = f"# {heading}\n\n{edition.format(version)}\n\n" + "".join(p for p in parts if re.match(sections, p))
	texts = {"index": index} | {name: read(folder / f"{name}.md") for name in names}
	done, titles, files = {}, {}, set()
	for name, text in texts.items():
		converter = Converter(folder, names)
		body = converter.blocks(text.splitlines())
		done[name] = (body, converter.heads)
		titles[name] = contents if name == "index" else converter.heads[0][2]
		files |= converter.files
	# リンク先の見出しがあるかを確かめる
	for name, (body, _) in done.items():
		for page, anchor in re.findall(r'href="(?:([\w]+)\.html)?#([^"]+)"', body):
			if html.unescape(anchor) not in [h[1] for h in done[page or name][1]]:
				sys.exit(f"{name}: リンク先の見出しがありません: {page}#{anchor}")
	target.mkdir(parents=True, exist_ok=True)
	for file in sorted(files):
		(target / file).parent.mkdir(parents=True, exist_ok=True)
		shutil.copyfile(folder / file, target / file)
	# index.html はビルドが新しさを調べるので、最後に書く
	for name in [*names, "index"]:
		body, heads = done[name]
		menu = ""
		for page, title in titles.items():
			menu += f'<li><a href="{page}.html"{" class=now" if page == name else ""}>{title}</a>'
			if page == name and page != "index":
				menu += "<ul>" + "".join(f'<li><a href="#{h[1]}">{re.sub("<.*?>", "", h[2])}</a></li>'
					for h in heads if h[0] == 2) + "</ul>"
			menu += "</li>"
		menu += f'<li><a href="{other[1]}">{other[0]}</a></li>'
		(target / f"{name}.html").write_text(f"""<!DOCTYPE html>
<html lang="{lang}"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>{re.sub("<.*?>", "", titles[name])} - MuFTDR2 {version}</title><style>{STYLE}</style></head>
<body><div class="page"><nav><ul>{menu}</ul></nav><main>
{body}
</main></div></body></html>
""", encoding="utf-8", newline="\n")
	print(f"=> {target} ({len(done)} ページ、添えたファイル {len(files)})")


main()
