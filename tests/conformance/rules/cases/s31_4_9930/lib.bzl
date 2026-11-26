module Lib;

public interface ITrans: IFailure
end ITrans;

public class NetErr(message: string): Exception(message), ITrans
end NetErr;

public class Raiser
  public static method Raise(k: int)
    if k = 1 then throw new NetErr("n"); end;
  end Raise;
end Raiser;
