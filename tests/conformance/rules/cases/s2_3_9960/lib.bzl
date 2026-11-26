module Lib;

import System.IO;

public interface IFailure
end IFailure;

public class Mine(message: string): Exception(message), IFailure
end Mine;

public class Sys(message: string): Exception(message), System.IFailure
end Sys;

public class R
  public static method Raise(kind: int)
    if kind = 1 then throw new IOException("io"); end if;
    if kind = 2 then throw new Mine("mine"); end if;
    if kind = 3 then throw new Sys("sys"); end if;
    throw new InvalidOperationException("other");
  end Raise;
end R;
