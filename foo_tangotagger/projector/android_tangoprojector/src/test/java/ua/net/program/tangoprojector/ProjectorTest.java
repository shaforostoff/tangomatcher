package ua.net.program.tangoprojector;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import org.junit.Test;

import java.util.Arrays;

public class ProjectorTest {
    @Test
    public void address() {
        assertEquals("pc:1945", Client.address("pc"));
        assertEquals("192.168.1.5:2000", Client.address("192.168.1.5:2000"));
        assertEquals("192.168.1.5:1945", Client.address("http://192.168.1.5:1945/"));
        assertNull(Client.address(""));
        assertNull(Client.address("pc:port"));
    }

    @Test
    public void answer() {
        Client.Endpoint e = Client.answer("10.0.0.2", "TANGOPROJECTOR!1 1946 DJ laptop");
        assertEquals("10.0.0.2:1946", e.address);
        assertEquals("DJ laptop", e.name);
        assertNull(Client.answer("10.0.0.2", "TANGOPROJECTOR!1 0 x"));
        assertNull(Client.answer("10.0.0.2", "TANGOPROJECTOR!1 99999 x"));
        assertNull(Client.answer("10.0.0.2", "TANGOPROJECTOR?1"));
    }

    @Test
    public void columnBreak() {
        assertEquals(1, Stage.columnBreak(Arrays.asList("a")));
        assertEquals(2, Stage.columnBreak(Arrays.asList("a", "b", "", "c", "d")));
        assertEquals(2, Stage.columnBreak(Arrays.asList("a", "b", "c", "d")));
    }
}
