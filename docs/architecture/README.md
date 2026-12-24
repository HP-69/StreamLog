# StreamLog Architecture & Eraser Diagrams

This folder contains the editable **Eraser.io DSL** diagrams referenced by the main [README.md](../../README.md).

## Files

| File | Contents |
|---|---|
| [streamlog-architecture.eraser](streamlog-architecture.eraser) | Full layered system architecture (Clients → Server/Protocol → Broker Core → Storage Engine → OS Layer → Disk Layout) |
| [streamlog-workflows.eraser](streamlog-workflows.eraser) | Dynamic workflow diagrams: **Produce & Segment Rolling**, **Consume & Consumer Group (at-least-once)**, and **Startup / Crash Recovery** |

## How to Open in Eraser.io

1. Go to [app.eraser.io](https://app.eraser.io) and create a new file.
2. Add a **Diagram as Code** block on the canvas.
3. Choose the diagram type:
   - `streamlog-architecture.eraser` → **Architecture Diagram**
   - `streamlog-workflows.eraser` section 1 (Produce) → **Sequence Diagram**
   - `streamlog-workflows.eraser` section 2 (Consume, uncomment lines) → **Sequence Diagram**
   - `streamlog-workflows.eraser` section 3 (Recovery, uncomment lines) → **Flowchart**
4. Paste the DSL and customize layout/export as PNG or SVG.

## Inline README Visuals

The root `README.md` embeds both:
- **Interactive Workflow Presentation**:
  - [`docs/presentation/index.html`](../presentation/index.html) — Self-contained 8-slide animated web deck with live simulators (works offline in any browser)
- **Animated SVG visuals** in [`docs/assets/`](../assets/) (zero external dependencies, dark GitHub-native theme):
  - [`hero-banner.svg`](../assets/hero-banner.svg) — Animated event streaming pipeline banner
  - [`architecture-flow.svg`](../assets/architecture-flow.svg) — Live layered architecture with animated produce, fetch, and flush paths
  - [`record-and-frame-layout.svg`](../assets/record-and-frame-layout.svg) — Exact binary layouts for records, TCP frames, and `offsets.dat`
- **Native GitHub Mermaid diagrams** rendered inline for every workflow (sequence, flowchart, state, and concurrency diagrams).
