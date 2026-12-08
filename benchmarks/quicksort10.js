const { performance } = require("node:perf_hooks");
const SOURCE = [91, 7, 42, 3, 88, 16, 55, 1, 73, 29];

function quicksort(a, lo, hi) {
  while (lo < hi) {
    let i = lo, j = hi;
    const pivot = a[Math.floor((lo + hi) / 2)];
    while (i <= j) {
      while (a[i] < pivot) i++;
      while (a[j] > pivot) j--;
      if (i <= j) {
        [a[i], a[j]] = [a[j], a[i]];
        i++; j--;
      }
    }
    if (j - lo < hi - i) {
      if (lo < j) quicksort(a, lo, j);
      lo = i;
    } else {
      if (i < hi) quicksort(a, i, hi);
      hi = j;
    }
  }
}

const deadline = performance.now() + 10000;
let count = 0, checksum = 0;
while (performance.now() < deadline) {
  for (let batch = 0; batch < 1024; batch++) {
    const values = SOURCE.slice();
    quicksort(values, 0, values.length - 1);
    let previous = values[0];
    for (let i = 1; i < values.length; i++) {
      const current = values[i];
      if (previous > current) throw new Error("validation failed");
      previous = current;
    }
    checksum += values[0] + values[values.length - 1];
    count++;
  }
}
console.log(`sorts=${count}`);
console.log(`checksum=${checksum}`);
