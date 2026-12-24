import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.Hashtable;

import org.elastos.carrier.Carrier;
import org.elastos.carrier.CarrierHandler;

/** Counts what the JNI layer leaves behind on the core's thread. See README.md. */
public class RefTest {
    static native double run(Carrier carrier, Object callbacks, int rounds, boolean all);

    static int calls;

    static void dump() throws Exception {
        Class.forName("dalvik.system.VMDebug").getMethod("dumpReferenceTables").invoke(null);
    }

    static void set(Object o, String name, Object value) throws Exception {
        Field f = Carrier.class.getDeclaredField(name);
        f.setAccessible(true);
        f.set(o, value);
    }

    public static void main(String[] args) throws Exception {
        Class.forName("org.elastos.carrier.Carrier");   // loads libcarrierjni.so
        System.load(args[0]);
        Object unsafe;
        Field f = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe");
        f.setAccessible(true);
        unsafe = f.get(null);
        final Carrier carrier = (Carrier) unsafe.getClass()
                .getMethod("allocateInstance", Class.class).invoke(unsafe, Carrier.class);
        set(carrier, "groups", new Hashtable());
        set(carrier, "handler", Proxy.newProxyInstance(RefTest.class.getClassLoader(),
                new Class[]{CarrierHandler.class}, new InvocationHandler() {
            public Object invoke(Object p, Method m, Object[] a) {
                calls++;
                return m.getReturnType() == boolean.class ? Boolean.TRUE : null;
            }
        }));
        Constructor<?> c = Class.forName("org.elastos.carrier.Carrier$Callbacks").getDeclaredConstructor();
        c.setAccessible(true);
        final Object callbacks = c.newInstance();

        final int rounds = Integer.parseInt(args[1]);
        final boolean all = args.length > 2 && args[2].equals("all");
        Thread t = new Thread() {
            public void run() {
                double us = RefTest.run(carrier, callbacks, rounds, all);
                System.out.println(rounds + (all ? " rounds of every callback: " : " messages: ")
                        + calls + " calls reached the handler, " + Math.round(us) + " us each at the end");
            }
        };
        t.start();
        t.join();
        System.exit(0);
    }
}
