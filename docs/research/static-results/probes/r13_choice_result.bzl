module M;
import System;
public class Doc(n: int)
  public property N: int => n;
end Doc;
public class Src(n: int)
  public property N: int => n;
end Src;
public choice Loaded
  Ok(owned d: Doc),
  Bad(at: Src?);
end Loaded;
public class P
  public static method Parse(s: Src): Loaded => Loaded.Ok(new Doc(s.N));
  public static method LoadFile(n: int): Loaded
    using var s := new Src(n);
    return Parse(s);
  end LoadFile;
  public static method Main(): int
    var l := LoadFile(4);
    case move l of
      Ok(d) => Console.WriteLine(d.N),
      Bad(_) => Console.WriteLine("bad"),
    end case;
    return 0;
  end Main;
end P;
