module Mid;
import LibA;
import LibB;
public class P
  public owned Fa: LibA.Box := new LibA.Box(1);
  public owned Fb: LibB.Box<int> := new LibB.Box<int>(2);
  public static method MakeA(v: int): owned LibA.Box
    return new LibA.Box(v);
  end MakeA;
  public static method MakeB(v: int): owned LibB.Box<int>
    return new LibB.Box<int>(v);
  end MakeB;
  public static method TakeA(b: LibA.Box): int
    return b.Val();
  end TakeA;
  public static method TakeB(b: LibB.Box<int>): int
    return b.Val();
  end TakeB;
  public static method TakeBs(b: LibB.Box<string>): int
    return b.Val();
  end TakeBs;
end P;
public class Sub : LibB.Box<int>
  public constructor()
    base(40);
  end constructor;
end Sub;
