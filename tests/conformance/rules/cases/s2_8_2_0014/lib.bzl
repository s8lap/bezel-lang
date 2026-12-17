module Libc;

public interface IPlainc
  method Takec(x: string): string;
end IPlainc;

public class PIdentc: IPlainc
  public constructor()
  end constructor;

  public method Takec(x: string): string
    return x;
  end Takec;
end PIdentc;
