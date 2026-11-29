package com.mycompany.foxlift;

import java.awt.BorderLayout;
import java.awt.FlowLayout;
import java.awt.GridLayout;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.net.ServerSocket;
import java.net.Socket;
import java.time.LocalDate;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;
import java.util.List;
import java.util.Locale;
import javax.swing.BorderFactory;
import javax.swing.JButton;
import javax.swing.JComboBox;
import javax.swing.JFrame;
import javax.swing.JLabel;
import javax.swing.JOptionPane;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JTable;
import javax.swing.JTextArea;
import javax.swing.SwingUtilities;
import javax.swing.table.DefaultTableModel;

public class InterfazServidor extends JFrame {

    private static final int PUERTO = 5000;
    private static final DateTimeFormatter FORMATO_FECHA = DateTimeFormatter.ofPattern("dd/MM/yyyy");
    private static final DateTimeFormatter FORMATO_HORA = DateTimeFormatter.ofPattern("HH:mm:ss");

    private final SimuladorSensor simulador;
    private final RegistroObjeto registro;
    private final ClasificadorCanica clasificador;
    private final LectorBluetooth lectorBluetooth = new LectorBluetooth();

    private final Object lockPersistencia = new Object();

    private ServerSocket servidorSocket;
    private volatile boolean servidorActivo;
    private volatile boolean modoEscapeActivo;

    // =====================================================
    // COMPONENTES DE INTERFAZ
    // =====================================================

    private JLabel lblEstadoServidor;
    private JLabel lblEstadoSensor;
    private JLabel lblDistancia;
    private JLabel lblTotal;
    private JLabel lblEstadoBluetooth;

    private JTable tablaObjetos;
    private DefaultTableModel modeloTabla;
    private JTextArea areaLog;

    private JButton btnSimular;
    private JButton btnLimpiar;

    private JComboBox<String> comboPuertosBluetooth;
    private JButton btnBuscarBluetooth;
    private JButton btnConectarBluetooth;
    private JButton btnDesconectarBluetooth;
    private JButton btnEncenderArduino;
    private JButton btnApagarArduino;

    // =====================================================
    // CONSTRUCTOR
    // =====================================================

    public InterfazServidor() {
        this.simulador = new SimuladorSensor();
        this.registro = new RegistroObjeto();
        this.clasificador = new ClasificadorCanica();
        this.modoEscapeActivo = false;

        configurarVentana();
        crearInterfaz();
        actualizarCantidadDesdeArchivo();
    }

    // =====================================================
    // CONFIGURAR VENTANA Y PANELES
    // =====================================================

    private void configurarVentana() {
        setTitle("FoxLift - Servidor Orquita");
        setSize(900, 650);
        setLocationRelativeTo(null);
        setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        setLayout(new BorderLayout(10, 10));
    }

    private JPanel crearPanelBluetooth() {
        JPanel panel = new JPanel(new FlowLayout(FlowLayout.CENTER, 8, 8));
        panel.setBorder(BorderFactory.createTitledBorder("Control Bluetooth - Arduino"));

        comboPuertosBluetooth = new JComboBox<>();
        btnBuscarBluetooth = new JButton("Buscar puertos");
        btnConectarBluetooth = new JButton("Conectar");
        btnDesconectarBluetooth = new JButton("Desconectar");
        btnEncenderArduino = new JButton("Encender modo autónomo");
        btnApagarArduino = new JButton("Apagar modo autónomo");
        lblEstadoBluetooth = new JLabel("Bluetooth: desconectado");

        btnBuscarBluetooth.addActionListener(e -> buscarPuertosBluetooth());
        btnConectarBluetooth.addActionListener(e -> conectarBluetooth());
        btnDesconectarBluetooth.addActionListener(e -> desconectarBluetooth());
        btnEncenderArduino.addActionListener(e -> enviarComandoArduino("A"));
        btnApagarArduino.addActionListener(e -> enviarComandoArduino("M"));

        panel.add(new JLabel("Puerto:"));
        panel.add(comboPuertosBluetooth);
        panel.add(btnBuscarBluetooth);
        panel.add(btnConectarBluetooth);
        panel.add(btnDesconectarBluetooth);
        panel.add(btnEncenderArduino);
        panel.add(btnApagarArduino);
        panel.add(lblEstadoBluetooth);

        establecerEstadoControlesBluetooth(false);
        buscarPuertosBluetooth();

        return panel;
    }

    private void crearInterfaz() {
        JPanel panelSuperior = new JPanel(new GridLayout(2, 2, 10, 5));
        lblEstadoServidor = new JLabel("Servidor: detenido");
        lblEstadoSensor = new JLabel("Sensor: esperando");
        lblDistancia = new JLabel("Distancia: -- cm");
        lblTotal = new JLabel("Registros: 0");

        panelSuperior.add(lblEstadoServidor);
        panelSuperior.add(lblEstadoSensor);
        panelSuperior.add(lblDistancia);
        panelSuperior.add(lblTotal);
        add(panelSuperior, BorderLayout.NORTH);

        modeloTabla = new DefaultTableModel(
                new Object[]{"ID", "Fecha", "Hora", "Distancia", "Clasificación"}, 0) {
            @Override
            public boolean isCellEditable(int row, int column) {
                return false;
            }
        };

        tablaObjetos = new JTable(modeloTabla);
        add(new JScrollPane(tablaObjetos), BorderLayout.CENTER);

        // Se inicializa areaLog ANTES de crearPanelBluetooth() para evitar NullPointerException
        areaLog = new JTextArea();
        areaLog.setEditable(false);
        areaLog.setRows(8);
        JScrollPane scrollLog = new JScrollPane(areaLog);

        btnSimular = new JButton("Simular detección");
        btnLimpiar = new JButton("Limpiar tabla");

        btnSimular.addActionListener(e -> {
            agregarLog("Solicitando medición al sensor...");
            simulador.enviarMedicion();
        });

        btnLimpiar.addActionListener(e -> {
            modeloTabla.setRowCount(0);
            agregarLog("Tabla limpiada.");
        });

        JPanel panelBotones = new JPanel(new FlowLayout(FlowLayout.CENTER));
        panelBotones.add(btnSimular);
        panelBotones.add(btnLimpiar);

        JPanel panelSur = new JPanel(new BorderLayout());
        panelSur.add(crearPanelBluetooth(), BorderLayout.NORTH);
        panelSur.add(scrollLog, BorderLayout.CENTER);
        panelSur.add(panelBotones, BorderLayout.SOUTH);

        add(panelSur, BorderLayout.SOUTH);
    }

    // =====================================================
    // CONTROL BLUETOOTH
    // =====================================================

    private void buscarPuertosBluetooth() {
        comboPuertosBluetooth.removeAllItems();
        List<String> puertos = LectorBluetooth.detectarPuertos();

        for (String puerto : puertos) {
            comboPuertosBluetooth.addItem(puerto);
        }

        if (puertos.isEmpty()) {
            agregarLog("No se encontraron puertos COM.");
        } else {
            agregarLog("Puertos seriales encontrados: " + puertos.size());
        }
    }

    private void conectarBluetooth() {
        String seleccionado = (String) comboPuertosBluetooth.getSelectedItem();

        if (seleccionado == null || seleccionado.isBlank()) {
            agregarLog("Seleccioná un puerto Bluetooth.");
            return;
        }

        String nombrePuerto = seleccionado.split(" - ")[0].trim();

        boolean iniciado = lectorBluetooth.iniciar(
                nombrePuerto,
                this::procesarMensajeBluetooth,
                this::procesarEstadoBluetooth
        );

        if (iniciado) {
            establecerEstadoControlesBluetooth(true);
            actualizarEstadoBluetooth("Bluetooth: conectado (" + nombrePuerto + ")");
            agregarLog("Conectado correctamente al Arduino en " + nombrePuerto + ".");
        } else {
            establecerEstadoControlesBluetooth(false);
            agregarLog("No se pudo conectar al puerto " + nombrePuerto + ".");
            JOptionPane.showMessageDialog(
                    this,
                    "No se pudo abrir el puerto Bluetooth.\nVerificá que esté emparejado y que ningún otro programa lo use.",
                    "Error Bluetooth",
                    JOptionPane.ERROR_MESSAGE
            );
        }
    }

    private void procesarMensajeBluetooth(String mensaje) {
        agregarLog("BLUETOOTH RECIBIDO: [" + mensaje + "]");

        if ("MODO_AUTONOMO_ON".equals(mensaje) || "MODO_AUTONOMO:ACTIVADO".equals(mensaje)) {
            actualizarEstadoBluetooth("Arduino: modo autónomo ACTIVADO");
        } else if ("MODO_MANUAL_ON".equals(mensaje)
                || "MODO_AUTONOMO:DESACTIVADO".equals(mensaje)
                || "MODO_AUTONOMO_OFF_TRAS_CAPTURA".equals(mensaje)) {
            actualizarEstadoBluetooth("Arduino: modo autónomo DESACTIVADO");
        } else if ("CAPTURA_COMPLETADA".equals(mensaje)) {
            actualizarEstadoSensor("Sensor Bluetooth: captura completada");
        } else if (mensaje.startsWith("OBJETO:")) {
            procesarLecturaBluetooth(mensaje);
        }
    }

    private void procesarEstadoBluetooth(String estado) {
        SwingUtilities.invokeLater(() -> {
            if (estado.startsWith("ERROR:")) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: error");
                agregarLog("ERROR BLUETOOTH: " + estado);
            } else if (estado.startsWith("DESCONECTADO_INESPERADO")) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: desconexión inesperada");
                agregarLog("ALERTA: Se perdió la conexión Bluetooth con el robot (" + estado + ").");
            } else if ("DESCONECTADO".equals(estado)) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: desconectado");
            }
        });
    }

    private void desconectarBluetooth() {
        lectorBluetooth.detener();
        establecerEstadoControlesBluetooth(false);
        actualizarEstadoBluetooth("Bluetooth: desconectado");
        agregarLog("Conexión Bluetooth cerrada.");
    }

    private void enviarComandoArduino(String comando) {
        if (!lectorBluetooth.estaConectado()) {
            agregarLog("No hay conexión Bluetooth con Arduino.");
            return;
        }

        if (lectorBluetooth.enviar(comando)) {
            if ("A".equals(comando)) {
                agregarLog("Comando A enviado (activar modo autónomo).");
            } else if ("M".equals(comando)) {
                agregarLog("Comando M enviado (desactivar modo autónomo).");
            } else {
                agregarLog("Comando '" + comando + "' enviado al Arduino.");
            }
        } else {
            agregarLog("Error enviando comando '" + comando + "' al Arduino.");
        }
    }

    private void establecerEstadoControlesBluetooth(boolean conectado) {
        SwingUtilities.invokeLater(() -> {
            btnBuscarBluetooth.setEnabled(!conectado);
            btnConectarBluetooth.setEnabled(!conectado);
            btnDesconectarBluetooth.setEnabled(conectado);
            btnEncenderArduino.setEnabled(conectado);
            btnApagarArduino.setEnabled(conectado);
        });
    }

    private void procesarLecturaBluetooth(String mensaje) {
        try {
            String valor = mensaje.substring("OBJETO:".length()).trim();
            double distancia = Double.parseDouble(valor);

            if (!Double.isFinite(distancia) || distancia < 3.0 || distancia > 35.0) {
                agregarLog("Lectura Bluetooth descartada por rango: " + distancia);
                return;
            }

            actualizarDistancia(distancia);
            actualizarEstadoSensor("Sensor Bluetooth: lectura recibida");
            agregarLog(String.format(Locale.US, "Lectura Bluetooth recibida: %.2f cm", distancia));

        } catch (Exception e) {
            agregarLog("Error procesando lectura Bluetooth: " + e.getMessage());
        }
    }

    // =====================================================
    // SERVIDOR TCP Y MEDICIONES
    // =====================================================

    public void iniciarServidor() {
        if (servidorActivo) {
            return;
        }

        servidorActivo = true;
        Thread hiloServidor = new Thread(this::ejecutarServidor, "Servidor-TCP");
        hiloServidor.start();
    }

    private void ejecutarServidor() {
        try {
            servidorSocket = new ServerSocket(PUERTO);
            agregarLog("Servidor TCP iniciado en puerto " + PUERTO + ".");
            actualizarEstadoServidor("Servidor: activo");

            while (servidorActivo) {
                Socket socket = servidorSocket.accept();
                agregarLog("Cliente conectado: " + socket.getInetAddress());

                Thread hiloCliente = new Thread(() -> atenderCliente(socket), "Cliente-Orquita");
                hiloCliente.start();
            }
        } catch (Exception e) {
            if (servidorActivo) {
                agregarLog("Error del servidor: " + e.getMessage());
            }
        }
    }

    private void atenderCliente(Socket socket) {
        try (BufferedReader entrada = new BufferedReader(
                new InputStreamReader(socket.getInputStream()))) {

            String mensaje;
            while ((mensaje = entrada.readLine()) != null) {
                procesarMedicion(mensaje);
            }
        } catch (Exception e) {
            agregarLog("Error atendiendo cliente: " + e.getMessage());
        } finally {
            try {
                socket.close();
            } catch (Exception ignored) {
            }
            agregarLog("Cliente desconectado.");
            actualizarEstadoSensor("Sensor: desconectado");
        }
    }

    private void procesarMedicion(String mensaje) {
        if (mensaje == null || !mensaje.startsWith("DISTANCIA:")) {
            agregarLog("Mensaje desconocido o vacío recibido.");
            return;
        }

        try {
            String[] partes = mensaje.split(";");
            if (partes.length < 5) {
                throw new IllegalArgumentException("Mensaje incompleto.");
            }

            double distancia = Double.parseDouble(partes[0].split(":")[1].trim());
            double diametro = Double.parseDouble(partes[1].split(":")[1].trim());
            double peso = Double.parseDouble(partes[2].split(":")[1].trim());
            double redondez = Double.parseDouble(partes[3].split(":")[1].trim());
            double densidad = Double.parseDouble(partes[4].split(":")[1].trim());

            if (!Double.isFinite(distancia) || !Double.isFinite(diametro)
                    || !Double.isFinite(peso) || !Double.isFinite(redondez)
                    || !Double.isFinite(densidad)) {
                throw new IllegalArgumentException("Valores numéricos inválidos.");
            }

            actualizarDistancia(distancia);
            actualizarEstadoSensor("Sensor: medición recibida");
            agregarLog(String.format(Locale.US, "Medición recibida: %.2f cm", distancia));

            if (distancia <= simulador.getDistanciaDeteccion()) {
                agregarLog("DISTANCIA DENTRO DEL RANGO DE DETECCIÓN.");

                CaracteristicasObjeto objeto = new CaracteristicasObjeto(diametro, peso, redondez, densidad);
                agregarLog("Características del objeto: " + objeto);

                String clasificacion = clasificador.clasificar(objeto);
                double[] salida = clasificador.obtenerSalida(objeto);

                agregarLog(String.format(
                        Locale.US,
                        "RED NEURONAL -> CANICA: %.4f | NO CANICA: %.4f | CLASIFICACIÓN: %s",
                        salida[0], salida[1], clasificacion
                ));

                registrarObjeto(distancia, clasificacion);
            } else {
                agregarLog("No se detectó ningún objeto dentro del rango.");
            }

        } catch (Exception e) {
            agregarLog("ERROR procesando medición: " + e.getMessage());
        }
    }

    // =====================================================
    // PERSISTENCIA Y MODO ESCAPE
    // =====================================================

    private void registrarObjeto(double distancia, String clasificacion) {
        synchronized (lockPersistencia) {
            try {
                agregarLog("Registrando captura en estomago.txt...");
                int id = registro.guardarObjeto(distancia, clasificacion);

                agregarLog("Registro guardado. ID: " + id + " | Clasificación: " + clasificacion);
                agregarFila(id, distancia, clasificacion);
                actualizarCantidadDesdeArchivo();

            } catch (Exception e) {
                agregarLog("ERROR guardando lectura: " + e.getMessage());
            }
        }
    }

    private void agregarFila(int id, double distancia, String clasificacion) {
        String fecha = LocalDate.now().format(FORMATO_FECHA);
        String hora = LocalTime.now().format(FORMATO_HORA);

        SwingUtilities.invokeLater(() -> modeloTabla.addRow(new Object[]{
                id,
                fecha,
                hora,
                String.format(Locale.US, "%.2f cm", distancia),
                clasificacion
        }));
    }

    private void actualizarCantidadDesdeArchivo() {
        int cantidad;
        synchronized (lockPersistencia) {
            cantidad = registro.contarRegistros();
        }

        SwingUtilities.invokeLater(() -> lblTotal.setText("Registros: " + cantidad));
    }

    public void modoEscape() {
        if (modoEscapeActivo) {
            return;
        }
        modoEscapeActivo = true;

        SwingUtilities.invokeLater(() -> {
            agregarLog("=================================");
            agregarLog("MODO ESCAPE DISPONIBLE (3 registros en estomago.txt)");
            agregarLog("=================================");

            JOptionPane.showMessageDialog(
                    this,
                    "¡ATENCIÓN!\n\nSe detectaron 3 registros válidos en estomago.txt.\nPUEDE ACTIVARSE EL MODO ESCAPE.",
                    "Modo Escape",
                    JOptionPane.WARNING_MESSAGE
            );
        });
    }

    // =====================================================
    // HELPERS DE INTERFAZ Y CIERRE
    // =====================================================

    public void agregarLog(String mensaje) {
        SwingUtilities.invokeLater(() -> {
            areaLog.append(mensaje + "\n");
            areaLog.setCaretPosition(areaLog.getDocument().getLength());
        });
    }

    private void actualizarEstadoServidor(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoServidor.setText(texto));
    }

    private void actualizarEstadoSensor(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoSensor.setText(texto));
    }

    private void actualizarDistancia(double distancia) {
        SwingUtilities.invokeLater(() ->
                lblDistancia.setText(String.format(Locale.US, "Distancia: %.2f cm", distancia)));
    }

    private void actualizarEstadoBluetooth(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoBluetooth.setText(texto));
    }

    public void detenerServidor() {
        servidorActivo = false;
        lectorBluetooth.detener();

        try {
            if (servidorSocket != null && !servidorSocket.isClosed()) {
                servidorSocket.close();
            }
        } catch (Exception e) {
            agregarLog("Error cerrando servidor: " + e.getMessage());
        }
    }
}