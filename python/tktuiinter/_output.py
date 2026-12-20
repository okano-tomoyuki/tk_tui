"""端末を使っている間の、標準出力と標準エラー出力の扱い。"""
import io


class Held(io.TextIOBase):
    """画面を使っている間の出力をためておき、終わってから元の出力先に書く。

    そのまま書くと、画面が崩れるうえに内容も読めない。
    """
    LIMIT = 1 << 20

    def __init__(self, stream, is_open):
        self._stream = stream
        self._is_open = is_open
        self._parts = []
        self._size = 0

    def write(self, s):
        if not self._is_open():
            self.release()
            return self._stream.write(s)
        self._parts.append(s)
        self._size += len(s)
        while self._size > self.LIMIT and len(self._parts) > 1:
            self._size -= len(self._parts.pop(0))
        return len(s)

    def flush(self):
        if not self._is_open():
            self.release()
            self._stream.flush()

    def release(self):
        parts, self._parts, self._size = self._parts, [], 0
        for s in parts:
            self._stream.write(s)

    def __getattr__(self, name):
        return getattr(self._stream, name)

    encoding = property(lambda self: self._stream.encoding)
    errors = property(lambda self: self._stream.errors)
    buffer = property(lambda self: self._stream.buffer)

    def fileno(self):
        return self._stream.fileno()

    def isatty(self):
        return self._stream.isatty()

    def writable(self):
        return True
