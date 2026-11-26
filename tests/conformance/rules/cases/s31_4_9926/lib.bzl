module Lib;

public class Halt(message: string): OperationCanceledException(message)
end Halt;

public class Base(message: string): Exception(message)
end Base;

public class Raiser
  public static method Raise(k: int)
    if k = 4 then throw new Base("x"); end;
  end Raise;
end Raiser;
