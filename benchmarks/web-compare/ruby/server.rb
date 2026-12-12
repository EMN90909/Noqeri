require 'socket'
require 'uri'

port = (ARGV[0] || 4000).to_i
server = TCPServer.new('127.0.0.1', port)
last = 'none'
count = 0
mutex = Mutex.new

loop do
  client = server.accept
  Thread.new(client) do |sock|
    begin
      req_line = sock.gets
      next unless req_line
      method, path = req_line.split(' ', 3)
      headers = {}
      while (line = sock.gets) && line != "\r\n"
        k, v = line.split(':', 2)
        headers[k.downcase.strip] = v.strip if k && v
      end
      body_in = ''
      if (cl = headers['content-length']&.to_i) && cl > 0
        body_in = sock.read(cl) || ''
      end

      status = '200 OK'
      body = ''
      if path == '/hello'
        body = '<p>hello</p>'
      elsif path.start_with?('/echo/')
        body = "<p>#{URI.decode_www_form_component(path[6..])}</p>"
      elsif path == '/read'
        mutex.synchronize { body = "<p>#{last}:#{count}</p>" }
      elsif path == '/write' && method == 'POST'
        params = URI.decode_www_form(body_in).to_h
        mutex.synchronize do
          last = params['v'] || 'bench'
          count += 1
        end
        body = 'ok'
      else
        status = '404 Not Found'
        body = 'nf'
      end

      sock.write("HTTP/1.1 #{status}\r\nContent-Type: text/html\r\nContent-Length: #{body.bytesize}\r\nConnection: close\r\n\r\n#{body}")
    rescue StandardError
    ensure
      sock.close rescue nil
    end
  end
end
