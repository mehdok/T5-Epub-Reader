# Reading menu and contents

**Implemented in firmware · panel verification pending**
[Open the interactive study](reading-preview.html) locally in a browser. Use ↑, ↓, Enter and Esc to simulate the wheel. The sample book and six pages per section are fictional. Typography, Settings and Library are destination placeholders. The screenshots below come from the firmware layout code.

| Reading menu | Table of contents |
| --- | --- |
| ![Reading menu with Continue reading highlighted](reading-menu.png) | ![Contents with the current section marked](reading-toc.png) |

## What should feel easy

- Continue reading after an accidental press with a second press.
- Look up a chapter without moving the bookmark. A reader browsing several sections can always find the original passage again.
- Get back to the library with one hold, or use the visible menu item without knowing a timed shortcut.
- Keep the normal reading page clear. Use the existing portrait screen, battery indicator, fixed interface font and inverted selection. The interactive browser study approximates the reader font.

## Controls

| Intent | Wheel | IO21 |
| --- | --- | --- |
| Previous page or row | Up | 0.5 to under 1.2 s |
| Next page or row | Down | Under 0.5 s |
| Open menu or select | Centre tap under 0.7 s | 1.2 to under 2 s |
| Back | Centre hold 0.7 to under 3 s | 2 to under 3 s |

Release to act. **Select on a reading page changes from Library to Reading menu.** Back on a reading page still goes straight to Library. Keep the existing 3 to under 5 second page redraw and 5 second Settings shortcut while reading. In the new menu and contents screens, longer holds act as Back, consistent with Settings. No new timing thresholds. Keep the library and Wi-Fi gestures unchanged.

## Reading menu

Show a full screen with a stable header, book title, current section and page within the current spine document. Use the title from the EPUB package when available and a cleaned filename otherwise. Show a numbered section until a reliable title is available. Fit long labels to one line with an ellipsis. Keep layout stable as focus moves. The page number follows the existing reader counter and can change with typography or orientation.

| Row | On press |
| --- | --- |
| Continue reading | Return to the displayed passage. Back does the same. |
| Table of contents | Open on the current section. Back restores focus on this row. |
| Typography | Open the existing preview on this passage. Cancel returns here. Apply saves globally and returns here. Reflow when returning to the book. |
| Images and links | Inspect the items on this page. The image viewer follows the book orientation in both fit and zoom modes. |
| Orientation | Cycle Portrait → Landscape left → Landscape right. Save the same global preference as Settings → Reading → Orientation. Stay in the portrait menu until Back or Continue reading. |
| Refresh page | Return to the exact passage with one forced full redraw. Avoid a second clear. |
| Settings | Open the existing Settings screen. Done or Back returns here. Sleep now restores the book before sleeping. |
| Back to library | Preserve the book position and highlight this book in Library. |

Always start on Continue. One step down reaches Contents. One step up wraps to Library. The short help line reflects the highlighted action. Direct Settings shortcuts from a reading page retain their existing return destination.

## Reading orientation

Book pages use 540 × 960 pixels in portrait and 960 × 540 in landscape. Switching between these sizes recalculates page breaks around the saved chapter offset. Switching between landscape directions keeps the page breaks. Both changes rebuild the visible page and its neighbors. The chapter and page sit above the text with the battery at the top right. In the image viewer the same header shows the zoom state.

The first page after a rotation gets a full refresh. Later turns follow the page refresh preference. Wake can reuse the panel only if the saved view, orientation and page checksum match.

## Contents

- Show seven entries at a time with a range such as **1–7 of 16**. These numbers represent list entries. Do not assign book-wide page numbers or infer percentage from chapter counts.
- The dot marks the section containing the last displayed position. The inverted row follows the wheel. On entry, focus that section and show its group. If no entry matches, focus the first item without a dot.
- Keep the book's order. Indent nested items one level and flatten deeper nesting. Show a short label in the row and up to three lines of the focused title below the list. Truncate at a glyph boundary. Stable row heights prevent focus changes from moving the rest of the text.
- Append Previous sections and Next sections only when available, followed by Back to menu. Wrap within the visible rows. Switching groups focuses the first item. The dot stays with its original entry even when it is off screen. From the first entry, two steps up reach Next sections when available.
- Selecting the marked entry resumes the exact page. Selecting a different entry opens the page containing its target and returns directly to reading. Moving focus, browsing another group or backing out never updates progress.
- If a link fails, keep the same highlight and show “Cannot open this section. Your place is saved.” in the detail area. Clear the message on movement. Back remains available. If saving itself failed, say “Could not save your place” instead.

## Sources and exceptional cases

| Book condition | Proposed behaviour |
| --- | --- |
| EPUB 3 navigation | Prefer the contents navigation document and retain nested labels and fragment identifiers. |
| EPUB 2 or missing usable EPUB 3 links | Try the NCX navigation map. |
| Neither source usable | List numbered sections in linear reading order. Make clear these are book sections, since a file may contain several chapters. |
| No usable sections | Show an explanation and Back to menu. Keep the open page available. |
| Several targets in one file | Match the nearest preceding resolved heading by normalized text offset. If offsets are unavailable, omit the dot when ambiguous. |
| Missing heading, unsupported link or empty target | Reject the jump without advancing to a different chapter. Skip nonselectable group labels while keeping their children. |

## Implementation and verification

1. **Screen flow and layout.** Model reading, reading menu and contents as separate views with explicit return destinations. Use the existing key events and pure C layout functions. Prototype with fixture data, including long titles and nested entries. Preserve the cached reading surface or regenerate it before returning.
2. **Book navigation data.** Extend the EPUB component beyond its current chapter-text API. Read package metadata and build a bounded index on demand. The current path resolver discards fragments. Split and retain them before resolving archive-relative paths. Map targets to linear spine indices and normalized UTF-8 byte offsets while extracting chapter text. Handle limits and invalid paths gracefully. Keep ordinary page turns independent of index building.
3. **Safe jumps.** Stage the destination in the spare chapter buffer, validate the target and paginate with the active typography. Keep the previous chapter, anchor and page recoverable until the new page displays successfully. Then update the checkpoint and rebuild adjacent pages. Preserve the existing save retry path. Reconstruct the prior page after a failed transfer.
4. **Refresh and sleep.** Use menu refresh preferences for both new screens. Moving the highlight should only change affected rows and help text. Use a full redraw across views. Keep page-turn and menu cleanup counts separate. Before idle sleep restore the last committed reading page, discard temporary focus and apply saved typography. Wake should resume that page without consuming the wake gesture as a turn.
5. **Verification.** Run host tests for wheel and IO21 routes, wrapping, missing navigation, EPUB 2 and 3, same-file anchors, UTF-8 offsets, failed jumps, save retries and reopening after reflow. On the panel, check font fit, repeated movement in Fast mode, full refresh count, chapter jump latency, sleep during browsing and recovery after a power cycle.

## Review walkthrough

1. Open the menu and press twice. You should be back at the menu with the same page underneath.
2. Move down and press. Move to the long sixth entry. Check that the dot stays on the fourth and the longer title appears below. Back twice should return to page 3.
3. Choose Next sections, open an entry and reopen Contents. The dot should move to the new section.
4. Choose Broken chapter link in the simulator, move down once and press. Back out and check that page 3 is intact. Try both fallback scenarios.

**Design decisions**

A centre tap opens the menu, selecting the current section resumes it, and seven entries fit each group. Bookmarks, arbitrary page jumps and a book-wide progress bar remain separate proposals.
