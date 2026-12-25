# RESON-8 docs

What is true of the code in this tree. When a change makes a page wrong, the change fixes the page; how things got here is in the commits.

| Page | What it covers |
|---|---|
| [Architecture](architecture.md) | the source tree, how a block of audio is made, the two cores, the engines and effects |
| [Performance](performance.md) | writing audio code for this chip: where to split a loop, what goes in RAM, how to measure |
| [Flash map](flash-map.md) | who owns each of the 256 flash sectors, and what an install writes |
| [Project format](project-format.md) | what a saved project is, and the rules for changing it |
| [Open work](open-work.md) | known problems, and what could come next |
| [Upstream](upstream/README.md) | what comes from LOOM-8, fm1-base and felucca-bsp, and how a change is ported |

To build it: [BUILDING.md](../BUILDING.md). The rules code follows: [CODING_STANDARDS.md](../CODING_STANDARDS.md). Where each part comes
from and its licence: [LICENSING.md](../LICENSING.md). The platform has its own docs in [base/](../base/README.md).

How to play it isn't here: the way of working is LOOM-8's, and [its manual](https://github.com/charlesvestal/fm1-loom/blob/main/docs/MANUAL.md)
describes it. Some pages and buttons differ.
