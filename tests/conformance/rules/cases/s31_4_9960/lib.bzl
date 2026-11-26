module Lib;

import System.IO;

public class Marked(message: string): Exception(message), IFailure
end Marked;

public class R
  public static method RaiseIo()
    throw new IOException("io");
  end RaiseIo;

  public static method RaiseMarked()
    throw new Marked("mk");
  end RaiseMarked;
end R;
