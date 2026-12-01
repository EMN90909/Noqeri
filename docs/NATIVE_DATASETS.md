# Native datasets and bounded rendering
Declare immutable literal rows in Noqeri views, then render a filtered, sorted and paginated window:

```noqeri
dataset inventory = [
    {name: "Apple", stock: 10},
    {name: "Banana", stock: 3}
]
route "/" {
    table { tbody {
        rows(inventory, "", "stock", "asc", 0, 20, item) {
            tr { td { item.name } td { item.stock } }
        }
    } }
}
```
The arguments are dataset identifier, ASCII case-insensitive substring, sort field,
direction (desc or asc), zero-based page, page size (1..100), and local row alias.
Numbers sort numerically when all matching values in the sort column are numeric;
otherwise strings sort case-insensitively. Sorting is stable. A page beyond the end
clamps to the last page. Unknown sort columns preserve source order. Literal
datasets are bounded to 4096 rows, 32 columns, and 256 bytes per cell. Native
serve-app actions can set the filter, sort and page variables with validated forms.
Repeated rows cannot declare server actions, and client emission is deliberately
unsupported. No browser script is emitted. These are in-memory literal datasets,
not an arbitrary database query or client-scroll virtualization implementation.
