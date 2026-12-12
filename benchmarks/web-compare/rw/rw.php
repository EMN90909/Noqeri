<?php
$b = str_repeat('A', 65536);
$f = fopen('/tmp/bench_php.bin', 'w');
for ($i = 0; $i < 1600; $i++) fwrite($f, $b);
fclose($f);
$f = fopen('/tmp/bench_php.bin', 'r');
$t = 0;
while (!feof($f)) { $t += strlen(fread($f, 65536)); }
fclose($f);
echo $t, "\n";
