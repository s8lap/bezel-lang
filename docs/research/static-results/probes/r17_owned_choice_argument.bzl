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
  Bad(at: Src);
end Loaded;
public class Program
  public static method Main(): int
    using var like := new Src(1);
    var at: (owned Loaded, Src) -> Src := lambda(owned l: Loaded, k: Src) => (case l of Bad(a) => a, Ok(_) => k);
    var r: Src := like;
    do
      using var x := new Src(7);
      var l := Loaded.Bad(x);
      r := at(move l, like);
    end;
    Console.WriteLine(r.N);
    return 0;
  end Main;
end Program;
