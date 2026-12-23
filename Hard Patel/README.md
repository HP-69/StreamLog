<div align="center">

<!-- HERO BANNER -->
<img src="assets/hero-banner.svg" alt="Hard Patel (@HP-69) — Systems Engineer & Full-Stack Builder" width="100%" />

<br /><br />

<!-- SOCIAL / CONTACT BADGES -->
<p align="center">
  <a href="https://codeforces.com/profile/Megatronus69">
    <img src="https://img.shields.io/badge/Codeforces-@Megatronus69-ff4d4d?style=for-the-badge&logo=codeforces&logoColor=f0f6fc&labelColor=13161c" alt="Codeforces @Megatronus69" />
  </a>
  &nbsp;
  <a href="https://github.com/HP-69">
    <img src="https://img.shields.io/badge/GitHub-@HP--69-f59e0b?style=for-the-badge&logo=github&logoColor=f0f6fc&labelColor=13161c" alt="GitHub @HP-69" />
  </a>
  &nbsp;
  <a href="mailto:hardyp1911@gmail.com">
    <img src="https://img.shields.io/badge/Email-hardyp1911%40gmail.com-10b981?style=for-the-badge&logo=gmail&logoColor=f0f6fc&labelColor=13161c" alt="Email hardyp1911@gmail.com" />
  </a>
</p>

<!-- ANCHOR NAV BAR -->
<p align="center">
  <sub>
    <a href="#projects"><strong>Projects</strong></a>
    &nbsp;·&nbsp;
    <a href="#streak--stats"><strong>Streak &amp; Stats</strong></a>
    &nbsp;·&nbsp;
    <a href="#competitive-programming"><strong>Competitive Programming</strong></a>
    &nbsp;·&nbsp;
    <a href="#tech-stack"><strong>Tech Stack</strong></a>
    &nbsp;·&nbsp;
    <a href="#snake"><strong>Snake</strong></a>
  </sub>
</p>

</div>

---

<!-- SECTION 01: PROJECTS -->
<a id="projects"></a>
<p align="center">
  <img src="assets/header-01-projects.svg" alt="01 Projects · System Workflows" width="100%" />
</p>

<!-- P1: STREAMLOG -->
<p align="center">
  <a href="https://github.com/HP-69/StreamLog">
    <img src="assets/projects/p1-header.svg" alt="P1 StreamLog — Persistent Event Streaming Broker (REPO ↗)" width="100%" />
  </a>
</p>

<p>
  <code>C++23</code> · <code>Boost.Asio</code> · <code>Binary TCP Protocol</code> · <code>Append-Only Log</code> · <code>Standard File I/O</code> · <code>std::shared_mutex</code> · <code>In-Memory Index</code> · <code>Windows</code>
</p>

<p align="center">
  <img src="assets/workflows/streamlog.svg" alt="StreamLog Architecture Diagram" width="100%" />
</p>

- Single-node persistent event streaming broker (mini-Kafka) built from scratch in **C++23** with custom binary TCP framing.
- Uses **append-only segment files** paired with an in-memory offset index guarded by `std::shared_mutex` for safe concurrent reads and sequential writes.

<br />

<!-- P2: NANODB -->
<p align="center">
  <a href="https://github.com/HP-69/NanoDB">
    <img src="assets/projects/p2-header.svg" alt="P2 NanoDB — Relational Database from Scratch (REPO ↗)" width="100%" />
  </a>
</p>

<p>
  <code>TypeScript</code> · <code>Node.js (22+)</code> · <code>Zero Dependencies</code> · <code>B+ Trees</code> · <code>4 KB Pages</code> · <code>WAL + CRC32</code> · <code>fsync</code> · <code>Recursive-Descent Parser</code>
</p>

<p align="center">
  <img src="assets/workflows/nanodb.svg" alt="NanoDB Architecture Diagram" width="100%" />
</p>

- SQLite-style relational database written from scratch in **TypeScript** on the Node.js standard library with **zero external runtime dependencies**.
- Stores tables and secondary indexes in **B+ trees** on 4096-byte big-endian pages, with a cost-aware query planner (`POINT LOOKUP`, `INDEX LOOKUP`, `RANGE SCAN`, `FULL SCAN`), before-image rollbacks, and **CRC32-checksummed WAL** crash recovery.

<br />

<!-- P3: PING -->
<p align="center">
  <a href="https://github.com/HP-69/Ping">
    <img src="assets/projects/p3-header.svg" alt="P3 Ping — Real-Time Messaging & Media Platform (REPO ↗)" width="100%" />
  </a>
</p>

<p>
  <code>JavaScript</code> · <code>React</code> · <code>Vite</code> · <code>Tailwind CSS</code> · <code>Node.js</code> · <code>Express</code> · <code>Socket.IO</code> · <code>MongoDB Atlas</code> · <code>GridFS</code>
</p>

<p align="center">
  <img src="assets/workflows/ping.svg" alt="Ping Architecture Diagram" width="100%" />
</p>

- Full-stack real-time messaging and media transport platform featuring instant presence synchronization, read receipts, and responsive chat UI.
- Streams large media uploads directly through **MongoDB GridFS** while coordinating low-latency delivery over **Socket.IO**.

---

<!-- SECTION 02: GITHUB TELEMETRY -->
<a id="streak--stats"></a>
<p align="center">
  <img src="assets/header-02-stats.svg" alt="02 GitHub Telemetry · Streak & Stats" width="100%" />
</p>

<!-- BASELINE SUMMARY BADGES -->
<p align="center">
  <img src="https://img.shields.io/badge/Contributions-829%2B-ff4d4d?style=flat-square&labelColor=13161c&logo=github&logoColor=f0f6fc" alt="829+ Contributions" />
  &nbsp;
  <img src="https://img.shields.io/badge/Repositories-17-f59e0b?style=flat-square&labelColor=13161c&logo=git&logoColor=f0f6fc" alt="17 Repositories" />
  &nbsp;
  <img src="https://img.shields.io/badge/Streak-Active%202026-10b981?style=flat-square&labelColor=13161c&logo=statuspage&logoColor=f0f6fc" alt="Active 2026 Streak" />
</p>

<!-- LIVE THEME-MATCHED CARDS -->
<div align="center">
<table>
  <tr>
    <td align="center" valign="middle" width="50%">
      <a href="https://github.com/HP-69">
        <img src="https://streak-stats.demolab.com?user=HP-69&hide_border=false&background=0d0f12&border=252a34&stroke=252a34&ring=ff4d4d&fire=f59e0b&currStreakNum=f0f6fc&sideNums=f0f6fc&currStreakLabel=ff4d4d&sideLabels=f59e0b&dates=8b949e&border_radius=10" alt="HP-69 GitHub Streak Stats" width="100%" />
      </a>
    </td>
    <td align="center" valign="middle" width="50%">
      <a href="https://github.com/HP-69">
        <img src="https://github-readme-stats.vercel.app/api?username=HP-69&show_icons=true&include_all_commits=true&hide_border=false&bg_color=0d0f12&border_color=252a34&border_radius=10&title_color=ff4d4d&icon_color=f59e0b&text_color=f0f6fc" alt="HP-69 GitHub Stats" width="100%" />
      </a>
    </td>
  </tr>
  <tr>
    <td colspan="2" align="center" valign="middle">
      <a href="https://github.com/HP-69">
        <img src="https://github-readme-stats.vercel.app/api/top-langs/?username=HP-69&layout=compact&hide_border=false&bg_color=0d0f12&border_color=252a34&border_radius=10&title_color=ff4d4d&text_color=f0f6fc" alt="HP-69 Top Languages" width="60%" />
      </a>
    </td>
  </tr>
</table>
</div>

---

<!-- SECTION 03: COMPETITIVE PROGRAMMING -->
<a id="competitive-programming"></a>
<p align="center">
  <img src="assets/header-03-cp.svg" alt="03 Competitive Programming" width="100%" />
</p>

<p align="center">
  <a href="https://codeforces.com/profile/Megatronus69">
    <img src="assets/section-cp.svg" alt="Codeforces @Megatronus69" width="100%" />
  </a>
</p>

---

<!-- SECTION 04: TECHNICAL STACK -->
<a id="tech-stack"></a>
<p align="center">
  <img src="assets/header-04-stack.svg" alt="04 Technical Stack" width="100%" />
</p>

<div align="center">
<table>
  <tr>
    <td align="left" width="22%"><strong>Languages</strong></td>
    <td align="left" width="78%">
      <img src="https://img.shields.io/badge/C%2B%2B23-0d0f12?style=flat-square&logo=cplusplus&logoColor=ff4d4d" alt="C++23" />
      <img src="https://img.shields.io/badge/TypeScript-0d0f12?style=flat-square&logo=typescript&logoColor=f59e0b" alt="TypeScript" />
      <img src="https://img.shields.io/badge/JavaScript-0d0f12?style=flat-square&logo=javascript&logoColor=fbbf24" alt="JavaScript" />
      <img src="https://img.shields.io/badge/SQL-0d0f12?style=flat-square&logo=postgresql&logoColor=10b981" alt="SQL" />
    </td>
  </tr>
  <tr>
    <td align="left"><strong>Systems &amp; Databases</strong></td>
    <td align="left">
      <img src="https://img.shields.io/badge/%E2%96%8E-B%2B%20Trees-13161c?style=flat-square&labelColor=ff4d4d" alt="B+ Trees" />
      <img src="https://img.shields.io/badge/%E2%96%8E-WAL%20%2F%20Recovery-13161c?style=flat-square&labelColor=e11d48" alt="WAL / Recovery" />
      <img src="https://img.shields.io/badge/%E2%96%8E-TCP%20Framing-13161c?style=flat-square&labelColor=ff4d4d" alt="TCP Framing" />
      <img src="https://img.shields.io/badge/%E2%96%8E-Boost.Asio-13161c?style=flat-square&labelColor=f59e0b" alt="Boost.Asio" />
      <img src="https://img.shields.io/badge/MongoDB%20Atlas-0d0f12?style=flat-square&logo=mongodb&logoColor=10b981" alt="MongoDB Atlas" />
      <img src="https://img.shields.io/badge/%E2%96%8E-GridFS-13161c?style=flat-square&labelColor=10b981" alt="GridFS" />
    </td>
  </tr>
  <tr>
    <td align="left"><strong>Web &amp; Real-Time</strong></td>
    <td align="left">
      <img src="https://img.shields.io/badge/Node.js-0d0f12?style=flat-square&logo=nodedotjs&logoColor=10b981" alt="Node.js" />
      <img src="https://img.shields.io/badge/Express-0d0f12?style=flat-square&logo=express&logoColor=f0f6fc" alt="Express" />
      <img src="https://img.shields.io/badge/React-0d0f12?style=flat-square&logo=react&logoColor=f59e0b" alt="React" />
      <img src="https://img.shields.io/badge/Vite-0d0f12?style=flat-square&logo=vite&logoColor=fbbf24" alt="Vite" />
      <img src="https://img.shields.io/badge/Tailwind%20CSS-0d0f12?style=flat-square&logo=tailwindcss&logoColor=ff4d4d" alt="Tailwind CSS" />
      <img src="https://img.shields.io/badge/Socket.IO-0d0f12?style=flat-square&logo=socketdotio&logoColor=f0f6fc" alt="Socket.IO" />
    </td>
  </tr>
  <tr>
    <td align="left"><strong>Tooling</strong></td>
    <td align="left">
      <img src="https://img.shields.io/badge/Git-0d0f12?style=flat-square&logo=git&logoColor=ff4d4d" alt="Git" />
      <img src="https://img.shields.io/badge/GitHub%20Actions-0d0f12?style=flat-square&logo=githubactions&logoColor=f59e0b" alt="GitHub Actions" />
      <img src="https://img.shields.io/badge/Linux%20%2F%20macOS%20%2F%20Windows-13161c?style=flat-square&logo=linux&logoColor=10b981" alt="Linux / macOS / Windows" />
    </td>
  </tr>
</table>
</div>

---

<!-- SECTION 05: CONTRIBUTION SNAKE -->
<a id="snake"></a>
<p align="center">
  <img src="assets/header-05-snake.svg" alt="05 Contribution Graph · Snake" width="100%" />
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/HP-69/HP-69/output/github-contribution-grid-snake-dark.svg" alt="Contribution Snake" width="100%" />
</p>

---

<p align="center">
  <sub>Crafted in obsidian, crimson &amp; amber · <strong>Hard Patel (@HP-69)</strong> · Build from scratch</sub>
</p>
