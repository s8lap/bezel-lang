module Mid;
import LibA;
import LibB;
public class Both : LibA.IFoo, LibB.IFoo<int>
  public method Foo(): int
    return 1;
  end Foo;
end Both;
public class OnlyA : LibA.IFoo
  public method Foo(): int
    return 2;
  end Foo;
end OnlyA;
public class OnlyB : LibB.IFoo<int>
  public method Foo(): int
    return 3;
  end Foo;
end OnlyB;
public class P
  public static method Take(a: LibA.Box): int
    return 10 + a.Val();
  end Take;
  public static method Take(b: LibB.Box<int>): int
    return 20 + b.Val();
  end Take;
  public static method TakeI(i: LibA.IFoo): int
    return 100 + i.Foo();
  end TakeI;
  public static method TakeI(i: LibB.IFoo<int>): int
    return 200 + i.Foo();
  end TakeI;
end P;
