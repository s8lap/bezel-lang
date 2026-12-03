module L;
public class Util
  public static method F(x: int): int return 1; end F;
  public static method F(x: int?): int return 2; end F;
  public static method F(ref x: int): int return 3; end F;
  public static method F(x: string): int return 4; end F;
  public static method F(x: Array<int>): int return 5; end F;
  public static method F(x: Array<string>): int return 6; end F;
  public static method F(x: Array<int>?): int return 7; end F;
  public static method F(x: double): int return 8; end F;
  public static method A(): (int) -> int return Util.F; end A;
  public static method B(): (int?) -> int return Util.F; end B;
  public static method C(): (ref int) -> int return Util.F; end C;
  public static method D(): (string) -> int return Util.F; end D;
  public static method E(): (Array<int>) -> int return Util.F; end E;
  public static method G(): (Array<string>) -> int return Util.F; end G;
  public static method H(): (Array<int>?) -> int return Util.F; end H;
  public static method I(): (double) -> int return Util.F; end I;
end Util;
public class Inst
  public K: int := 0;
  public constructor(k: int) K := k; end constructor;
  public method M(): int return K; end M;
  public static method M2(): int return 100; end M2;
  public method N(): int return K + 1000; end N;
  public static method Mk(b: Inst): () -> int return b.M; end Mk;
  public static method MkS(): () -> int return Inst.M2; end MkS;
end Inst;
