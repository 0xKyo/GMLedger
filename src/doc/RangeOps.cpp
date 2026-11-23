// Operaciones del documento sobre selecciones que cruzan bloques (borrar, copiar, pegar, dar formato).
// Todo es independiente de la interfaz: el editor visual solo traduce ratón y teclado a estas funciones.
#include <algorithm>

#include "doc/Document.h"

namespace dw::doc {

namespace {

struct TextParts {
  std::string prefix;
  Inline inl;
};

TextParts partsOf(const Block& b) {
  const Document::SplitBlock sp = Document::splitPrefix(b);
  return {sp.prefix, Inline::parse(sp.content)};
}

void setParts(Block& b, const std::string& prefix, const Inline& inl) { b.raw = prefix + inl.serialize(b.type == BlockType::Paragraph); }

}  // namespace

std::size_t Document::textLength(int block) const {
  if (block < 0 || block >= static_cast<int>(blocks.size())) return 0;
  const Block& b = blocks[static_cast<std::size_t>(block)];
  return isTextBlock(b) ? partsOf(b).inl.size() : 0;
}

DocPos Document::endOfDocument() const {
  const int last = static_cast<int>(blocks.size()) - 1;
  return {std::max(0, last), last >= 0 ? textLength(last) : 0};
}

std::string Document::plainText(int block) const {
  if (block < 0 || block >= static_cast<int>(blocks.size())) return {};
  const Block& b = blocks[static_cast<std::size_t>(block)];
  return isTextBlock(b) ? partsOf(b).inl.plain() : b.raw;
}

DocPos Document::deleteRange(DocPos s, DocPos e) {
  const int n = static_cast<int>(blocks.size());
  if (n == 0) return {};
  s.block = std::clamp(s.block, 0, n - 1);
  e.block = std::clamp(e.block, 0, n - 1);
  if (e < s) std::swap(s, e);
  if (s == e) return s;
  Block& A = blocks[static_cast<std::size_t>(s.block)];
  Block& B = blocks[static_cast<std::size_t>(e.block)];
  const bool aText = isTextBlock(A), bText = isTextBlock(B);

  if (s.block == e.block) {
    if (aText) {
      TextParts p = partsOf(A);
      p.inl.erase(s.idx, e.idx);
      setParts(A, p.prefix, p.inl);
      return s;
    }
    // un bloque que no es de texto, seleccionado entero: queda un párrafo vacío
    A.raw.clear();
    A.type = BlockType::Paragraph;
    A.level = 0;
    A.ordered = false;
    return {s.block, 0};
  }

  const std::string sepAfter = B.sep;
  Inline tail;
  std::string tailPrefix;
  if (bText) {
    TextParts pb = partsOf(B);
    tail = pb.inl.slice(e.idx, pb.inl.size());
    tailPrefix = pb.prefix;
  }

  if (aText) {
    TextParts pa = partsOf(A);
    Inline left = pa.inl.slice(0, s.idx);
    left.append(tail);
    setParts(A, pa.prefix, left);
    blocks.erase(blocks.begin() + s.block + 1, blocks.begin() + e.block + 1);
    blocks[static_cast<std::size_t>(s.block)].sep = sepAfter;
    fixListSeparators(s.block);
    return s;
  }
  if (bText) {
    // el rango empieza en un bloque especial: desaparece, y el final conserva el resto de su texto
    setParts(B, tailPrefix, tail);
    blocks.erase(blocks.begin() + s.block, blocks.begin() + e.block);
    fixListSeparators(s.block);
    return {s.block, 0};
  }
  blocks.erase(blocks.begin() + s.block, blocks.begin() + e.block + 1);
  if (blocks.empty()) {
    Block empty;
    empty.uid = newUid();
    blocks.push_back(empty);
    return {0, 0};
  }
  const int at = std::min(s.block, static_cast<int>(blocks.size()) - 1);
  fixListSeparators(at);
  return {at, 0};
}

Clip Document::copyRange(DocPos s, DocPos e) const {
  Clip clip;
  const int n = static_cast<int>(blocks.size());
  if (n == 0) return clip;
  s.block = std::clamp(s.block, 0, n - 1);
  e.block = std::clamp(e.block, 0, n - 1);
  if (e < s) std::swap(s, e);
  for (int k = s.block; k <= e.block; ++k) {
    Block copy = blocks[static_cast<std::size_t>(k)];
    if (k > s.block) clip.plain += '\n';
    if (isTextBlock(copy)) {
      TextParts p = partsOf(copy);
      const std::size_t from = k == s.block ? std::min(s.idx, p.inl.size()) : 0;
      const std::size_t to = k == e.block ? std::min(e.idx, p.inl.size()) : p.inl.size();
      const Inline part = p.inl.slice(from, std::max(from, to));
      setParts(copy, p.prefix, part);
      clip.plain += part.plain();
    } else {
      clip.plain += copy.raw;
    }
    copy.uid = 0;
    clip.blocks.push_back(std::move(copy));
  }
  return clip;
}

DocPos Document::pasteClip(DocPos at, const Clip& clip) {
  const int n = static_cast<int>(blocks.size());
  if (clip.blocks.empty() || n == 0) return at;
  at.block = std::clamp(at.block, 0, n - 1);
  if (!isTextBlock(blocks[static_cast<std::size_t>(at.block)])) {  // cursor en un bloque especial: se pega debajo
    const Caret c = insertAfter(at.block, BlockType::Paragraph);
    return pasteClip({c.block, 0}, clip);
  }
  const BlockType tType = blocks[static_cast<std::size_t>(at.block)].type;
  TextParts pt = partsOf(blocks[static_cast<std::size_t>(at.block)]);
  at.idx = std::min(at.idx, pt.inl.size());
  Inline left = pt.inl.slice(0, at.idx);
  const Inline right = pt.inl.slice(at.idx, pt.inl.size());
  const Block& f0 = clip.blocks.front();

  if (clip.blocks.size() == 1 && isTextBlock(f0)) {  // una sola pieza de texto: se mezcla en el lugar
    left.append(partsOf(f0).inl);
    const std::size_t caret = left.size();
    left.append(right);
    setParts(blocks[static_cast<std::size_t>(at.block)], pt.prefix, left);
    return {at.block, caret};
  }

  std::size_t first = 0;
  if (isTextBlock(f0)) {
    left.append(partsOf(f0).inl);
    first = 1;
  }
  setParts(blocks[static_cast<std::size_t>(at.block)], pt.prefix, left);
  int cur = at.block;
  auto insertBlock = [&](const std::string& raw) {
    const Caret c = insertAfter(cur, BlockType::Paragraph);
    blocks[static_cast<std::size_t>(c.block)].raw = raw;
    retype(c.block);
    fixListSeparators(c.block);
    cur = c.block;
  };
  const std::size_t m = clip.blocks.size();
  for (std::size_t k = first; k < m; ++k) {
    const Block& f = clip.blocks[k];
    if (k + 1 == m && isTextBlock(f)) {
      TextParts pf = partsOf(f);
      Inline merged = pf.inl;
      const std::size_t caret = merged.size();
      merged.append(right);
      insertBlock(pf.prefix + merged.serialize(f.type == BlockType::Paragraph));
      return {cur, caret};
    }
    insertBlock(f.raw);
  }
  // el último bloque pegado no es de texto: lo que seguía al cursor queda en un párrafo propio
  insertBlock(pt.prefix + right.serialize(tType == BlockType::Paragraph));
  return {cur, 0};
}

bool Document::toggleRange(DocPos s, DocPos e, std::uint8_t flag) {
  const int n = static_cast<int>(blocks.size());
  if (n == 0) return false;
  s.block = std::clamp(s.block, 0, n - 1);
  e.block = std::clamp(e.block, 0, n - 1);
  if (e < s) std::swap(s, e);
  struct Seg {
    int block;
    TextParts parts;
    std::size_t a, b;
  };
  std::vector<Seg> segs;
  for (int k = s.block; k <= e.block; ++k) {
    const Block& b = blocks[static_cast<std::size_t>(k)];
    if (!isTextBlock(b)) continue;
    TextParts p = partsOf(b);
    const std::size_t from = k == s.block ? std::min(s.idx, p.inl.size()) : 0;
    const std::size_t to = k == e.block ? std::min(e.idx, p.inl.size()) : p.inl.size();
    if (from >= to) continue;
    segs.push_back({k, std::move(p), from, to});
  }
  if (segs.empty()) return false;
  bool all = true;
  for (const auto& sg : segs) all = all && sg.parts.inl.allHave(sg.a, sg.b, flag);
  for (auto& sg : segs) {
    sg.parts.inl.applyFlag(sg.a, sg.b, flag, !all);
    setParts(blocks[static_cast<std::size_t>(sg.block)], sg.parts.prefix, sg.parts.inl);
  }
  return true;
}

void Document::convertRange(int first, int last, BlockType type, int level, bool ordered) {
  for (int k = std::max(0, first); k <= last && k < static_cast<int>(blocks.size()); ++k) {
    if (!isTextBlock(blocks[static_cast<std::size_t>(k)])) continue;
    retype(k);
    convert(k, type, level, ordered);
  }
}

}  // namespace dw::doc
