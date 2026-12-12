buf = 'A' * 65536
File.open('/tmp/bench_rb.bin', 'wb') do |f|
  1600.times { f.write(buf) }
end
total = 0
File.open('/tmp/bench_rb.bin', 'rb') do |f|
  while (chunk = f.read(65536))
    total += chunk.bytesize
  end
end
puts total
