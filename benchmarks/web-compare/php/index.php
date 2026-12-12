<?php
$p = parse_url($_SERVER['REQUEST_URI'], PHP_URL_PATH);
$f = sys_get_temp_dir() . '/phpbench_state';
if ($p === '/hello') {
    echo '<p>hello</p>';
} elseif (strpos($p, '/echo/') === 0) {
    echo '<p>' . urldecode(substr($p, 6)) . '</p>';
} elseif ($p === '/read') {
    $s = @file_get_contents($f) ?: "none:0";
    echo "<p>$s</p>";
} elseif ($p === '/write' && $_SERVER['REQUEST_METHOD'] === 'POST') {
    $c = (int)(explode(':', @file_get_contents($f) ?: 'x:0')[1]) + 1;
    file_put_contents($f, ($_POST['v'] ?? '') . ":$c");
    echo 'ok';
} elseif (strpos($p, '/static/') === 0) {
    $x = __DIR__ . '/../pub/' . urldecode(substr($p, 8));
    if (is_file($x)) readfile($x);
    else { http_response_code(404); echo 'nf'; }
} else {
    http_response_code(404);
    echo 'nf';
}
